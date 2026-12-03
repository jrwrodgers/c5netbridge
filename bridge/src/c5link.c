/* GPL-3.0-or-later. */
#include <string.h>
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "usb/cdc_acm_host.h"
#include "usb/usb_host.h"
#include "c5link.h"
#include "server.h"
#include "settings.h"

static const char *TAG = "c5";

#define C5_UART UART_NUM_1
#define RX_STREAM_BYTES 4096
/* The C5 firmware's presence probe (its link.h): one 0xFF byte, answered
 * with these four bytes on the same port. Sent only while no client owns
 * the link, about once a second. */
#define PROBE_BYTE 0xFF
static const uint8_t probe_reply[] = {0xFF, 'W', '5', '8'};
#define PROBE_PERIOD_MS 1000
#define ALIVE_US 3500000 /* three missed probes: the C5 is gone */

/* Espressif's USB Serial/JTAG (the C5's USB port): VID 0x303A, PID 0x1001. */
#define C5_USB_VID 0x303A
#define C5_USB_PID 0x1001

static StreamBufferHandle_t rx;
static SemaphoreHandle_t tx_lock;
static volatile int64_t alive_us = -ALIVE_US, probe_us;
static unsigned probe_match;
static c5_stats_t st;
static cdc_acm_dev_hdl_t usb_dev;
static SemaphoreHandle_t usb_gone;

static void to_stream(const uint8_t *d, size_t n) {
    size_t k = xStreamBufferSend(rx, d, n, 0);
    st.rx_bytes += k;
    st.rx_dropped += n - k;
}

/* ---- UART ---- */

static QueueHandle_t uart_events;

static void uart_task(void *arg) {
    (void)arg;
    uint8_t buf[256];
    for (;;) {
        uart_event_t ev;
        if (xQueueReceive(uart_events, &ev, portMAX_DELAY) != pdTRUE) continue;
        switch (ev.type) {
        case UART_DATA:
            for (;;) {
                int n = uart_read_bytes(C5_UART, buf, sizeof(buf), 0);
                if (n <= 0) break;
                to_stream(buf, (size_t)n);
            }
            break;
        case UART_FIFO_OVF:
        case UART_BUFFER_FULL:
            st.rx_dropped++;
            uart_flush_input(C5_UART);
            xQueueReset(uart_events);
            break;
        case UART_FRAME_ERR:
        case UART_PARITY_ERR:
            st.uart_errors++; /* e.g. the C5 ROM's 115200 boot banner */
            break;
        default:
            break;
        }
    }
}

static void probe_task(void *arg) {
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(PROBE_PERIOD_MS));
        if (!server_link_idle()) continue;
        uint8_t b = PROBE_BYTE;
        probe_match = 0;
        probe_us = esp_timer_get_time();
        c5_write(&b, 1);
        st.probes++;
    }
}

static esp_err_t uart_start(void) {
    uart_config_t uc = {
        .baud_rate = (int)S.uart_baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t e = uart_driver_install(C5_UART, 4096, 0, 32, &uart_events, 0);
    if (e == ESP_OK) e = uart_param_config(C5_UART, &uc);
    if (e == ESP_OK) e = uart_set_pin(C5_UART, S.uart_tx, S.uart_rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (e == ESP_OK) e = gpio_set_pull_mode((gpio_num_t)S.uart_rx, GPIO_PULLUP_ONLY);
    /* Pass bytes on two byte times after the line goes quiet, or every 32. */
    if (e == ESP_OK) e = uart_set_rx_full_threshold(C5_UART, 32);
    if (e == ESP_OK) e = uart_set_rx_timeout(C5_UART, 2);
    if (e != ESP_OK) return e;
    xTaskCreate(uart_task, "c5uart", 3072, NULL, 12, NULL);
    xTaskCreate(probe_task, "c5probe", 2560, NULL, 5, NULL);
    return ESP_OK;
}

/* ---- USB host (the C5's USB Serial/JTAG as a CDC-ACM device) ---- */

static bool usb_rx_cb(const uint8_t *data, size_t len, void *arg) {
    (void)arg;
    to_stream(data, len);
    return true;
}

static void usb_event_cb(const cdc_acm_host_dev_event_data_t *ev, void *arg) {
    (void)arg;
    if (ev->type == CDC_ACM_HOST_DEVICE_DISCONNECTED) xSemaphoreGive(usb_gone);
}

static void usb_lib_task(void *arg) {
    (void)arg;
    for (;;) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

/* Opens the C5 whenever it is plugged in (or reboots: it re-enumerates).
 * The control lines are never touched: on the C5's USB, DTR/RTS changes can
 * reset it, and nothing here needs them. */
static void usb_open_task(void *arg) {
    (void)arg;
    const cdc_acm_host_device_config_t cfg = {
        .connection_timeout_ms = 1000,
        .out_buffer_size = 512,
        .in_buffer_size = 512,
        .event_cb = usb_event_cb,
        .data_cb = usb_rx_cb,
        .user_arg = NULL,
    };
    for (;;) {
        cdc_acm_dev_hdl_t dev = NULL;
        if (cdc_acm_host_open(C5_USB_VID, C5_USB_PID, 0, &cfg, &dev) != ESP_OK || !dev) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        xSemaphoreTake(usb_gone, 0);
        xSemaphoreTake(tx_lock, portMAX_DELAY);
        usb_dev = dev;
        xSemaphoreGive(tx_lock);
        st.usb_opens++;
        ESP_LOGW(TAG, "C5 USB open");
        xSemaphoreTake(usb_gone, portMAX_DELAY);
        xSemaphoreTake(tx_lock, portMAX_DELAY);
        usb_dev = NULL;
        xSemaphoreGive(tx_lock);
        cdc_acm_host_close(dev);
        ESP_LOGW(TAG, "C5 USB gone");
    }
}

static esp_err_t usb_start(void) {
    usb_gone = xSemaphoreCreateBinary();
    const usb_host_config_t host = {.skip_phy_setup = false, .intr_flags = ESP_INTR_FLAG_LEVEL1};
    esp_err_t e = usb_host_install(&host);
    if (e != ESP_OK) return e;
    xTaskCreate(usb_lib_task, "usblib", 4096, NULL, 15, NULL);
    const cdc_acm_host_driver_config_t drv = {
        .driver_task_stack_size = 4096,
        .driver_task_priority = 14,
        .xCoreID = 0,
        .new_dev_cb = NULL,
    };
    e = cdc_acm_host_install(&drv);
    if (e != ESP_OK) return e;
    xTaskCreate(usb_open_task, "c5usb", 4096, NULL, 6, NULL);
    return ESP_OK;
}

/* ---- common ---- */

esp_err_t c5_start(void) {
    rx = xStreamBufferCreate(RX_STREAM_BYTES, 1);
    tx_lock = xSemaphoreCreateMutex();
    if (!rx || !tx_lock) return ESP_ERR_NO_MEM;
    return S.link == LINK_UART ? uart_start() : usb_start();
}

esp_err_t c5_write(const uint8_t *data, size_t n) {
    if (!n) return ESP_OK;
    esp_err_t e = ESP_OK;
    xSemaphoreTake(tx_lock, portMAX_DELAY);
    if (S.link == LINK_UART) {
        if (uart_write_bytes(C5_UART, data, n) != (int)n) e = ESP_FAIL;
    } else if (usb_dev) {
        e = cdc_acm_host_data_tx_blocking(usb_dev, data, n, 200);
    } else {
        e = ESP_ERR_INVALID_STATE;
    }
    if (e == ESP_OK) st.tx_bytes += n;
    xSemaphoreGive(tx_lock);
    return e;
}

size_t c5_read(uint8_t *buf, size_t cap, TickType_t wait) { return xStreamBufferReceive(rx, buf, cap, wait); }
size_t c5_bytes_waiting(void) { return xStreamBufferBytesAvailable(rx); }

void c5_flush_driver(void) {
    if (S.link == LINK_UART) uart_flush_input(C5_UART);
}

bool c5_present(void) {
    if (S.link == LINK_USB) return usb_dev != NULL;
    return esp_timer_get_time() - alive_us < ALIVE_US;
}

void c5_mark_alive(void) { alive_us = esp_timer_get_time(); }

void c5_probe_rx(const uint8_t *data, size_t n) {
    for (size_t j = 0; j < n; j++) {
        if (data[j] == probe_reply[probe_match]) {
            if (++probe_match == sizeof(probe_reply)) {
                probe_match = 0;
                st.probe_replies++;
                c5_mark_alive();
            }
        } else {
            probe_match = data[j] == probe_reply[0];
        }
    }
}

int64_t c5_last_probe_us(void) { return probe_us; }

void c5_stats(c5_stats_t *s) { *s = st; }

const char *c5_state(void) {
    if (S.link == LINK_USB) return usb_dev ? "usb_open" : "usb_none";
    return c5_present() ? "answering" : "silent";
}
