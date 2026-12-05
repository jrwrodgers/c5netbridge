/* GPL-3.0-or-later.
 *
 * Settings changes go to P (pending) and take effect after SAVE and REBOOT;
 * STATUS? shows what runs now. Commands:
 *   INFO, STATUS?, HELP
 *   NET DHCP | NET STATIC <ip> <mask> <gateway> [dns]
 *   NAME <hostname>, PORT <tcp port>, CONSOLE <tcp port>|OFF
 *   LINK USB | LINK UART [<tx> <rx> [baud]]
 *   C5 <command>      a text command to the C5 (only while no client owns the link)
 *   BEEP PASS|OFF, BEEP VOL <0-100>, BEEP PITCH FIXED|SEAT, BEEP TEST [seat 1-8], BEEP?
 *                     pass beeps on the speaker: at once, kept by SAVE
 *   SAVE, REBOOT, DEFAULTS */
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "board.h"
#include "c5link.h"
#include "console.h"
#include "eth.h"
#include "beep.h"
#include "led.h"
#include "server.h"
#include "settings.h"

static SemaphoreHandle_t lock;

static void outf(console_out_t out, void *ctx, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void outf(console_out_t out, void *ctx, const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    out(ctx, buf);
}

static void ip_str(uint32_t a, char *s, size_t n) {
    esp_ip4_addr_t ip = {.addr = a};
    snprintf(s, n, IPSTR, IP2STR(&ip));
}

static bool parse_ip(const char *s, uint32_t *a) {
    esp_ip4_addr_t ip;
    if (esp_netif_str_to_ip4(s, &ip) != ESP_OK) return false;
    *a = ip.addr;
    return true;
}

static void send_status(console_out_t out, void *ctx) {
    char ip[16], mask[16], gw[16], mac[18];
    eth_ip_info(ip, mask, gw, sizeof(ip));
    eth_mac_str(mac, sizeof(mac));
    c5_stats_t c;
    c5_stats(&c);
    server_stats_t s;
    server_stats(&s);
    char *buf = malloc(1024);
    if (!buf) return;
    snprintf(buf, 1024,
             "STATUS {\"version\":\"%s\",\"uptime_s\":%" PRIu32 ",\"mac\":\"%s\",\"hostname\":\"%s\","
             "\"eth\":\"%s\",\"dhcp\":%d,\"ip\":\"%s\",\"mask\":\"%s\",\"gw\":\"%s\",\"port\":%u,\"console_port\":%u,"
             "\"led\":\"%s\",\"link\":\"%s\",\"uart\":{\"tx\":%d,\"rx\":%d,\"baud\":%" PRIu32 "},\"c5\":\"%s\","
             "\"listening\":%d,\"clients\":%d,\"owner\":\"%s\",\"connections\":%" PRIu32 ",\"takeovers\":%" PRIu32
             ",\"refused\":%" PRIu32 ",\"to_c5_bytes\":%" PRIu32 ",\"from_c5_bytes\":%" PRIu32
             ",\"to_client_bytes\":%" PRIu32 ",\"c5_rx_dropped\":%" PRIu32 ",\"uart_errors\":%" PRIu32
             ",\"probes\":%" PRIu32 ",\"probe_replies\":%" PRIu32 ",\"usb_opens\":%" PRIu32 ",\"heap\":%" PRIu32
             ",\"pending\":%d}\n",
             esp_app_get_description()->version, (uint32_t)(esp_timer_get_time() / 1000000), mac, S.hostname,
             eth_link_up() ? "up" : "down", S.dhcp, ip, mask, gw, S.tcp_port, S.console_port, led_state(), link_mode_name(S.link),
             S.uart_tx, S.uart_rx, S.uart_baud, c5_state(), s.listening, s.clients, s.owner, s.connections,
             s.takeovers, s.refused, c.tx_bytes, c.rx_bytes, s.to_client_bytes, c.rx_dropped, c.uart_errors,
             c.probes, c.probe_replies, c.usb_opens, (uint32_t)esp_get_free_heap_size(), settings_pending());
    out(ctx, buf);
    free(buf);
}

static void send_pending(console_out_t out, void *ctx) {
    char ip[16], mask[16], gw[16], dns[16];
    ip_str(P.ip, ip, sizeof(ip));
    ip_str(P.mask, mask, sizeof(mask));
    ip_str(P.gw, gw, sizeof(gw));
    ip_str(P.dns, dns, sizeof(dns));
    outf(out, ctx,
         "PENDING {\"dhcp\":%d,\"ip\":\"%s\",\"mask\":\"%s\",\"gw\":\"%s\",\"dns\":\"%s\",\"hostname\":\"%s\","
         "\"port\":%u,\"console_port\":%u,\"link\":\"%s\",\"uart\":{\"tx\":%d,\"rx\":%d,\"baud\":%" PRIu32 "}}\n",
         P.dhcp, ip, mask, gw, dns, P.hostname, P.tcp_port, P.console_port, link_mode_name(P.link), P.uart_tx,
         P.uart_rx, P.uart_baud);
}

static bool valid_hostname(const char *s) {
    size_t n = strlen(s);
    if (!n || n >= sizeof(P.hostname)) return false;
    for (size_t j = 0; j < n; j++) {
        char c = s[j];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == '-' && j && j + 1 < n)))
            return false;
    }
    return true;
}

/* GPIOs the UART may use. On the S3: not flash/PSRAM (26-37), USB (19, 20), the W5500's
 * (9-14), the LED (21) or strapping pins (0, 3, 45, 46). */
static bool uart_pin_ok(long n) {
#if CONFIG_IDF_TARGET_ESP32P4
    return n >= 0 && n < 64 && ((UART_PIN_MASK >> n) & 1);
#else
    return n >= 1 && n <= 48 && n != 3 && !(n >= 9 && n <= 14) && n != 19 && n != 20 && !(n >= 21 && n <= 37) &&
           n != 45 && n != 46;
#endif
}

static void handle(const char *line, console_out_t out, void *ctx) {
    char a[48], b[48], c[48], d[48];
    long x, y, z;
    char extra;
    if (!strcmp(line, "HELP")) {
        out(ctx, "OK INFO STATUS? PENDING? NET DHCP|NET STATIC ip mask gw [dns] NAME host PORT n CONSOLE n|OFF "
                 "LINK USB|LINK UART [tx rx [baud]] C5 cmd BEEP PASS|OFF BEEP VOL n BEEP PITCH FIXED|SEAT BEEP TEST [seat] "
                 "BEEP? SAVE REBOOT DEFAULTS\n");
    } else if (!strcmp(line, "INFO")) {
        char ip[16], mask[16], gw[16], mac[18];
        eth_ip_info(ip, mask, gw, sizeof(ip));
        eth_mac_str(mac, sizeof(mac));
        outf(out, ctx, "INFO widscan58-bridge|%s|%s|%s|%s\n", esp_app_get_description()->version, mac, ip, S.hostname);
    } else if (!strcmp(line, "STATUS?")) {
        send_status(out, ctx);
    } else if (!strcmp(line, "PENDING?")) {
        send_pending(out, ctx);
    } else if (!strcmp(line, "NET DHCP")) {
        P.dhcp = 1;
        out(ctx, "OK\n");
    } else if (sscanf(line, "NET STATIC %47s %47s %47s %47s %c", a, b, c, d, &extra) == 4 ||
               sscanf(line, "NET STATIC %47s %47s %47s %c", a, b, c, &extra) == 3) {
        uint32_t ip, mask, gw, dns = 0;
        int k = sscanf(line, "NET STATIC %47s %47s %47s %47s", a, b, c, d);
        if (!parse_ip(a, &ip) || !parse_ip(b, &mask) || !parse_ip(c, &gw) || (k == 4 && !parse_ip(d, &dns))) {
            out(ctx, "ERR address\n");
            return;
        }
        P.dhcp = 0;
        P.ip = ip;
        P.mask = mask;
        P.gw = gw;
        P.dns = dns;
        out(ctx, "OK\n");
    } else if (sscanf(line, "NAME %47s %c", a, &extra) == 1) {
        if (!valid_hostname(a)) {
            out(ctx, "ERR name\n");
            return;
        }
        strcpy(P.hostname, a);
        out(ctx, "OK\n");
    } else if (sscanf(line, "PORT %ld %c", &x, &extra) == 1) {
        if (x < 1 || x > 65535 || x == P.console_port) {
            out(ctx, "ERR port\n");
            return;
        }
        P.tcp_port = (uint16_t)x;
        out(ctx, "OK\n");
    } else if (!strcmp(line, "CONSOLE OFF")) {
        P.console_port = 0;
        out(ctx, "OK\n");
    } else if (sscanf(line, "CONSOLE %ld %c", &x, &extra) == 1) {
        if (x < 1 || x > 65535 || x == P.tcp_port) {
            out(ctx, "ERR port\n");
            return;
        }
        P.console_port = (uint16_t)x;
        out(ctx, "OK\n");
    } else if (!strcmp(line, "LINK USB")) {
        P.link = LINK_USB;
        out(ctx, "OK\n");
    } else if (!strcmp(line, "LINK UART")) {
        P.link = LINK_UART;
        out(ctx, "OK\n");
    } else if (sscanf(line, "LINK UART %ld %ld %c", &x, &y, &extra) == 2 ||
               sscanf(line, "LINK UART %ld %ld %ld %c", &x, &y, &z, &extra) == 3) {
        if (sscanf(line, "LINK UART %ld %ld %ld", &x, &y, &z) < 3) z = P.uart_baud;
        if (!uart_pin_ok(x) || !uart_pin_ok(y) || x == y) {
            out(ctx, "ERR link_pin\n");
            return;
        }
        if (z < 115200 || z > 3000000) {
            out(ctx, "ERR link_baud\n");
            return;
        }
        P.link = LINK_UART;
        P.uart_tx = (int8_t)x;
        P.uart_rx = (int8_t)y;
        P.uart_baud = (uint32_t)z;
        out(ctx, "OK\n");
    } else if (!strncmp(line, "C5 ", 3) && line[3]) {
        char *reply = malloc(2048);
        if (!reply) return;
        if (!server_c5_command(line + 3, reply, 2048)) out(ctx, "ERR busy (a client owns the link)\n");
        else if (!reply[0]) out(ctx, "ERR no_reply\n");
        else out(ctx, reply);
        free(reply);
    } else if (!strcmp(line, "BEEP?")) {
        uint32_t replies, passes;
        server_lap_stats(&replies, &passes);
        outf(out, ctx,
             "BEEP {\"speaker\":\"%s\",\"mode\":\"%s\",\"vol\":%u,\"pitch\":\"%s\",\"beeps\":%" PRIu32
             ",\"lap_replies\":%" PRIu32 ",\"passes\":%" PRIu32 "}\n",
             beep_speaker(), S.beep == BEEP_PASS ? "PASS" : "OFF", S.beep_vol,
             S.beep_pitch == BEEP_PITCH_SEAT ? "SEAT" : "FIXED", beep_count(), replies, passes);
    } else if (!strcmp(line, "BEEP PASS") || !strcmp(line, "BEEP OFF")) {
        S.beep = P.beep = line[5] == 'P' ? BEEP_PASS : BEEP_OFF;
        out(ctx, "OK\n");
    } else if (!strcmp(line, "BEEP PITCH FIXED") || !strcmp(line, "BEEP PITCH SEAT")) {
        S.beep_pitch = P.beep_pitch = line[11] == 'S' ? BEEP_PITCH_SEAT : BEEP_PITCH_FIXED;
        out(ctx, "OK\n");
    } else if (sscanf(line, "BEEP VOL %ld %c", &x, &extra) == 1) {
        if (x < 0 || x > 100) {
            out(ctx, "ERR range 0-100\n");
            return;
        }
        S.beep_vol = P.beep_vol = (uint8_t)x;
        out(ctx, "OK\n");
    } else if (!strcmp(line, "BEEP TEST") || sscanf(line, "BEEP TEST %ld %c", &x, &extra) == 1) {
        const bool seat = strcmp(line, "BEEP TEST") != 0;
        if (seat && (x < 1 || x > 8)) {
            out(ctx, "ERR seat 1-8\n");
            return;
        }
        if (strcmp(beep_speaker(), "ok")) {
            outf(out, ctx, "ERR speaker %s\n", beep_speaker());
            return;
        }
        beep_test(seat ? (int)x - 1 : -1);
        out(ctx, "OK\n");
    } else if (!strcmp(line, "SAVE")) {
        esp_err_t e = settings_save();
        if (e != ESP_OK) outf(out, ctx, "ERR save %s\n", esp_err_to_name(e));
        else out(ctx, settings_pending() ? "OK (REBOOT to apply)\n" : "OK\n");
    } else if (!strcmp(line, "DEFAULTS")) {
        esp_err_t e = settings_erase();
        if (e != ESP_OK) outf(out, ctx, "ERR %s\n", esp_err_to_name(e));
        else out(ctx, "OK (REBOOT to apply)\n");
    } else if (!strcmp(line, "REBOOT")) {
        out(ctx, "OK REBOOT\n");
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    } else {
        out(ctx, "ERR command\n");
    }
}

void console_handle(const char *line, console_out_t out, void *ctx) {
    if (!lock) lock = xSemaphoreCreateMutex();
    xSemaphoreTake(lock, portMAX_DELAY);
    handle(line, out, ctx);
    xSemaphoreGive(lock);
}

static void local_out(void *ctx, const char *text) {
    (void)ctx;
#if CONSOLE_ON_UART
    uart_write_bytes(UART_NUM_0, text, strlen(text));
#else
    usb_serial_jtag_write_bytes(text, strlen(text), pdMS_TO_TICKS(100));
#endif
}

static void local_console_task(void *arg) {
    (void)arg;
    char line[160];
    size_t used = 0;
    for (;;) {
        uint8_t buf[64];
#if CONSOLE_ON_UART
        int n = uart_read_bytes(UART_NUM_0, buf, sizeof(buf), pdMS_TO_TICKS(20));
#else
        int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), portMAX_DELAY);
#endif
        for (int j = 0; j < n; j++) {
            char b = (char)buf[j];
            if (b == '\r') continue;
            if (b != '\n') {
                if (used < sizeof(line)) line[used++] = b;
                continue;
            }
            if (used >= sizeof(line)) local_out(NULL, "ERR command_length\n");
            else if (used) {
                line[used] = 0;
                console_handle(line, local_out, NULL);
            }
            used = 0;
        }
    }
}

void console_local_start(void) {
#if CONSOLE_ON_UART
    if (uart_driver_install(UART_NUM_0, 512, 2048, 0, NULL, 0) != ESP_OK) return;
#else
    usb_serial_jtag_driver_config_t cfg = {.tx_buffer_size = 2048, .rx_buffer_size = 512};
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return;
#endif
    xTaskCreate(local_console_task, "usbcon", 6144, NULL, 4, NULL);
}
