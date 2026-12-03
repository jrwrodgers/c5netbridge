/* GPL-3.0-or-later. */
#include <stdbool.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "board.h"
#include "c5link.h"
#include "eth.h"
#include "led.h"
#include "server.h"
#include "settings.h"

#if LED_WS2812
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#endif

static const char *TAG = "led";

#define TICK_MS 50

typedef enum { NO_LINK, NO_IP, NO_C5, READY, BRIDGING } state_t;

static state_t state(void) {
    if (!eth_link_up()) return NO_LINK;
    if (!eth_has_ip()) return NO_IP;
    if (server_has_owner()) return BRIDGING;
    return c5_present() ? READY : NO_C5;
}

const char *led_state(void) {
    static const char *const names[] = {"no_link", "no_ip", "no_c5", "ready", "bridging"};
    return names[state()];
}

static bool lit(state_t s, uint32_t ms) {
    switch (s) {
    case NO_LINK:
        return ms % 2000 < 100;
    case NO_IP:
        return ms % 1000 < 500;
    case NO_C5:
        ms %= 1500;
        return ms < 100 || (ms >= 250 && ms < 350);
    case READY:
        return true;
    default:
        return ms % 100 < 50;
    }
}

#if LED_WS2812
/* Dim blue: the same byte (the third) in RGB and GRB order. */
#define LED_LEVEL 24
static rmt_channel_handle_t chan;
static rmt_encoder_handle_t enc;

static esp_err_t led_init(void) {
    const rmt_tx_channel_config_t cc = {
        .gpio_num = LED_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10000000, /* 0.1 us */
        .mem_block_symbols = 48,
        .trans_queue_depth = 1,
    };
    const rmt_bytes_encoder_config_t ec = {
        .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9},
        .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3},
        .flags.msb_first = 1,
    };
    esp_err_t e = rmt_new_tx_channel(&cc, &chan);
    if (e == ESP_OK) e = rmt_new_bytes_encoder(&ec, &enc);
    if (e == ESP_OK) e = rmt_enable(chan);
    return e;
}

static void led_set(bool on) {
    static uint8_t px[3]; /* kept: sent in the background */
    const rmt_transmit_config_t tc = {.loop_count = 0};
    if (rmt_tx_wait_all_done(chan, 10) != ESP_OK) return;
    px[2] = on ? LED_LEVEL : 0;
    rmt_transmit(chan, enc, px, sizeof(px), &tc);
}
#else
static esp_err_t led_init(void) {
    const gpio_config_t c = {.pin_bit_mask = BIT64(LED_GPIO), .mode = GPIO_MODE_OUTPUT};
    return gpio_config(&c);
}

static void led_set(bool on) { gpio_set_level(LED_GPIO, on); }
#endif

static void led_task(void *arg) {
    (void)arg;
    int last = -1;
    for (;;) {
        int on = lit(state(), (uint32_t)(esp_timer_get_time() / 1000));
        if (on != last) led_set(on);
        last = on;
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

void led_start(void) {
    /* Pins saved before the LED had this one. */
    if (S.link == LINK_UART && (S.uart_tx == LED_GPIO || S.uart_rx == LED_GPIO)) return;
    esp_err_t e = led_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "%s", esp_err_to_name(e));
        return;
    }
    xTaskCreate(led_task, "led", 3072, NULL, 1, NULL);
}
