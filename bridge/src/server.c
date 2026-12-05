/* GPL-3.0-or-later.
 *
 * Node port (default 2217): RotorHazard's serial node protocol, byte for
 * byte, between one TCP client and the C5.
 * - The client that last sent data owns the link: its bytes go to the C5,
 *   the C5's bytes go to it, and the previous owner is closed. Clients that
 *   connect and close without sending (RotorHazard's reachability checks)
 *   never disturb the owner, and a reconnecting server takes over a
 *   half-open connection at once.
 * - The port listens only while the C5 answers (or a client owns the link).
 *   RotorHazard opens a configured node port when it appears; a port that is
 *   there but yields no node is not retried until it disappears and comes
 *   back.
 * - TCP_NODELAY and short keepalive on every client, and no buffering:
 *   bytes are forwarded as soon as they arrive.
 * Console port (default 2218): console.c's commands, one per line. */
#include <errno.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "c5link.h"
#include "console.h"
#include "eth.h"
#include "beep.h"
#include "lapwatch.h"
#include "server.h"
#include "settings.h"

static const char *TAG = "server";

#define MAX_CLIENTS 4
#define MAX_CONSOLES 2
#define CON_LINE_MAX 160
/* A probe reply still on its way when a client takes over is flushed: wait
 * this long after the probe before flushing. */
#define PROBE_GUARD_US 10000

typedef struct {
    int fd;
    struct sockaddr_in addr;
} client_t;

typedef struct {
    int fd;
    size_t used;
    char line[CON_LINE_MAX];
} console_t;

static client_t cl[MAX_CLIENTS];
static console_t con[MAX_CONSOLES];
static int node_listen = -1, con_listen = -1;
static SemaphoreHandle_t lock; /* owner, cl[].fd, discard, capture */
static volatile int owner = -1;
/* Pass beeps: the owner's traffic, watched after it is sent on. */
static lapwatch_t lw;
static size_t discard;
static volatile bool capture;
static char *cap_buf;
static size_t cap_len, cap_cap;
static volatile int64_t cap_last_us;
static server_stats_t st;

static void set_opts(int fd) {
    int one = 1, idle = 5, intvl = 1, cnt = 3;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
    struct timeval tv = {.tv_sec = 1};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

static int open_listener(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(fd, 2) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Caller holds lock. */
static void drop_client(int i) {
    if (cl[i].fd < 0) return;
    if (owner == i) {
        owner = -1;
        c5_mark_alive(); /* it was talking until now: start the probes' clock */
    }
    close(cl[i].fd);
    cl[i].fd = -1;
}

static void take_over(int i) {
    int64_t wait = c5_last_probe_us() + PROBE_GUARD_US - esp_timer_get_time();
    if (S.link == LINK_UART && wait > 0) vTaskDelay(pdMS_TO_TICKS(wait / 1000 + 1));
    xSemaphoreTake(lock, portMAX_DELAY);
    if (owner >= 0 && owner != i) {
        drop_client(owner);
        st.takeovers++;
    }
    owner = i;
    lapwatch_reset(&lw);
    /* Nothing the C5 sent before belongs to the new client. */
    c5_flush_driver();
    discard = c5_bytes_waiting();
    xSemaphoreGive(lock);
}

static void close_all_clients(void) {
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int i = 0; i < MAX_CLIENTS; i++) drop_client(i);
    xSemaphoreGive(lock);
}

/* C5 -> owner, or (no owner) to the probe matcher and a console command. */
static void forward_task(void *arg) {
    (void)arg;
    uint8_t buf[512];
    for (;;) {
        size_t n = c5_read(buf, sizeof(buf), portMAX_DELAY);
        if (!n) continue;
        xSemaphoreTake(lock, portMAX_DELAY);
        size_t off = discard < n ? discard : n;
        discard -= off;
        if (off < n) {
            if (owner >= 0) {
                int fd = cl[owner].fd;
                size_t done = off;
                while (done < n) {
                    int k = send(fd, buf + done, n - done, 0);
                    if (k <= 0) {
                        /* Dead or stuck: let the network task close it. */
                        shutdown(fd, SHUT_RDWR);
                        break;
                    }
                    done += (size_t)k;
                }
                st.to_client_bytes += done - off;
                beep_passes(lapwatch_c5(&lw, buf + off, n - off));
            } else {
                c5_probe_rx(buf + off, n - off);
                if (capture) {
                    size_t k = n - off;
                    if (k > cap_cap - 1 - cap_len) k = cap_cap - 1 - cap_len;
                    memcpy(cap_buf + cap_len, buf + off, k);
                    cap_len += k;
                    cap_last_us = esp_timer_get_time();
                }
            }
        }
        xSemaphoreGive(lock);
    }
}

static void console_out(void *ctx, const char *text) {
    int fd = (int)(intptr_t)ctx;
    size_t n = strlen(text);
    while (n) {
        int k = send(fd, text, n, 0);
        if (k <= 0) return;
        text += k;
        n -= (size_t)k;
    }
}

static void console_rx(console_t *c) {
    char buf[64];
    int n = recv(c->fd, buf, sizeof(buf), 0);
    if (n <= 0) {
        close(c->fd);
        c->fd = -1;
        return;
    }
    for (int j = 0; j < n; j++) {
        char b = buf[j];
        if (b == '\r') continue;
        if (b == '\n') {
            c->line[c->used < CON_LINE_MAX ? c->used : CON_LINE_MAX - 1] = 0;
            if (c->used >= CON_LINE_MAX) console_out((void *)(intptr_t)c->fd, "ERR command_length\n");
            else if (c->used) console_handle(c->line, console_out, (void *)(intptr_t)c->fd);
            c->used = 0;
        } else if (c->used < CON_LINE_MAX) {
            c->line[c->used++] = b;
        } else {
            c->used = CON_LINE_MAX; /* too long: refused at the newline */
        }
    }
}

static void accept_client(void) {
    struct sockaddr_in a;
    socklen_t al = sizeof(a);
    int fd = accept(node_listen, (struct sockaddr *)&a, &al);
    if (fd < 0) return;
    st.connections++;
    xSemaphoreTake(lock, portMAX_DELAY);
    int slot = -1;
    for (int i = 0; i < MAX_CLIENTS && slot < 0; i++)
        if (cl[i].fd < 0) slot = i;
    if (slot < 0) {
        /* Full: make room by closing the oldest connection that isn't the owner. */
        for (int i = 0; i < MAX_CLIENTS && slot < 0; i++)
            if (i != owner) slot = i;
        drop_client(slot);
        st.refused++;
    }
    set_opts(fd);
    cl[slot].fd = fd;
    cl[slot].addr = a;
    xSemaphoreGive(lock);
}

static void accept_console(void) {
    struct sockaddr_in a;
    socklen_t al = sizeof(a);
    int fd = accept(con_listen, (struct sockaddr *)&a, &al);
    if (fd < 0) return;
    for (int i = 0; i < MAX_CONSOLES; i++) {
        if (con[i].fd < 0) {
            set_opts(fd);
            con[i].fd = fd;
            con[i].used = 0;
            return;
        }
    }
    console_out((void *)(intptr_t)fd, "ERR busy\n");
    close(fd);
}

static void net_task(void *arg) {
    (void)arg;
    uint8_t buf[512];
    for (;;) {
        bool ip = eth_has_ip();
        bool want = ip && (owner >= 0 || c5_present());
        if (want && node_listen < 0) {
            node_listen = open_listener(S.tcp_port);
            if (node_listen >= 0) ESP_LOGW(TAG, "listening on %u", S.tcp_port);
        } else if (!want && node_listen >= 0) {
            close(node_listen);
            node_listen = -1;
            close_all_clients();
            ESP_LOGW(TAG, "not listening (%s)", ip ? "C5 not answering" : "no IP");
        }
        if (ip && S.console_port && con_listen < 0) {
            con_listen = open_listener(S.console_port);
        } else if (!ip && con_listen >= 0) {
            close(con_listen);
            con_listen = -1;
            for (int i = 0; i < MAX_CONSOLES; i++)
                if (con[i].fd >= 0) {
                    close(con[i].fd);
                    con[i].fd = -1;
                }
        }
        st.listening = node_listen >= 0;

        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = -1;
#define ADD(fd)                                                                                                        \
    do {                                                                                                               \
        if ((fd) >= 0) {                                                                                               \
            FD_SET((fd), &rfds);                                                                                       \
            if ((fd) > maxfd) maxfd = (fd);                                                                            \
        }                                                                                                              \
    } while (0)
        ADD(node_listen);
        ADD(con_listen);
        for (int i = 0; i < MAX_CLIENTS; i++) ADD(cl[i].fd);
        for (int i = 0; i < MAX_CONSOLES; i++) ADD(con[i].fd);
#undef ADD
        if (maxfd < 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        struct timeval tv = {.tv_sec = 0, .tv_usec = 200000};
        if (select(maxfd + 1, &rfds, NULL, NULL, &tv) <= 0) continue;

        if (node_listen >= 0 && FD_ISSET(node_listen, &rfds)) accept_client();
        if (con_listen >= 0 && FD_ISSET(con_listen, &rfds)) accept_console();
        for (int i = 0; i < MAX_CLIENTS; i++) {
            int fd = cl[i].fd;
            if (fd < 0 || !FD_ISSET(fd, &rfds)) continue;
            int n = recv(fd, buf, sizeof(buf), 0);
            if (n <= 0) {
                xSemaphoreTake(lock, portMAX_DELAY);
                if (cl[i].fd == fd) drop_client(i);
                xSemaphoreGive(lock);
                continue;
            }
            if (owner != i) take_over(i);
            /* Seen before it goes out, so the watcher knows which command
             * the C5's reply answers. A few microseconds. */
            xSemaphoreTake(lock, portMAX_DELAY);
            if (owner == i) lapwatch_client(&lw, buf, (size_t)n);
            xSemaphoreGive(lock);
            if (c5_write(buf, (size_t)n) == ESP_OK) st.from_client_bytes += (uint32_t)n;
        }
        for (int i = 0; i < MAX_CONSOLES; i++)
            if (con[i].fd >= 0 && FD_ISSET(con[i].fd, &rfds)) console_rx(&con[i]);
    }
}

esp_err_t server_start(void) {
    lock = xSemaphoreCreateMutex();
    if (!lock) return ESP_ERR_NO_MEM;
    for (int i = 0; i < MAX_CLIENTS; i++) cl[i].fd = -1;
    for (int i = 0; i < MAX_CONSOLES; i++) con[i].fd = -1;
    xTaskCreate(forward_task, "fwd", 4096, NULL, 11, NULL);
    xTaskCreate(net_task, "net", 6144, NULL, 10, NULL);
    return ESP_OK;
}

bool server_has_owner(void) { return owner >= 0; }

void server_lap_stats(uint32_t *replies, uint32_t *passes) {
    *replies = lw.replies;
    *passes = lw.passes;
}

bool server_link_idle(void) { return owner < 0 && !capture; }

bool server_c5_command(const char *line, char *out, size_t cap) {
    if (owner >= 0 || cap < 2) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    cap_buf = out;
    cap_cap = cap;
    cap_len = 0;
    cap_last_us = 0;
    capture = true;
    xSemaphoreGive(lock);
    c5_write((const uint8_t *)line, strlen(line));
    c5_write((const uint8_t *)"\n", 1);
    /* The reply is one or more lines: wait until 100 ms after it stops, at
     * most 600 ms. */
    int64_t start = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10));
        int64_t now = esp_timer_get_time();
        if (now - start > 600000) break;
        if (cap_last_us && now - cap_last_us > 100000) break;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    capture = false;
    out[cap_len] = 0;
    cap_buf = NULL;
    xSemaphoreGive(lock);
    return true;
}

void server_stats(server_stats_t *s) {
    xSemaphoreTake(lock, portMAX_DELAY);
    *s = st;
    s->clients = 0;
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (cl[i].fd >= 0) s->clients++;
    s->owner[0] = 0;
    if (owner >= 0) {
        char ip[16];
        inet_ntoa_r(cl[owner].addr.sin_addr, ip, sizeof(ip));
        snprintf(s->owner, sizeof(s->owner), "%s:%u", ip, ntohs(cl[owner].addr.sin_port));
    }
    xSemaphoreGive(lock);
}
