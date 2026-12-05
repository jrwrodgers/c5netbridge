/* Widscan58 network bridge for the Waveshare ESP32-S3-ETH: RotorHazard's
 * serial node protocol between a TCP port and a Widscan58 C5 (UART or the
 * C5's USB). GPL-3.0-or-later. See README.md at the repo root. */
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "board.h"
#include "c5link.h"
#include "console.h"
#include "eth.h"
#include "beep.h"
#include "led.h"
#include "server.h"
#include "settings.h"

static const char *TAG = "bridge";

#ifdef BOOT_BUTTON
/* Holding BOOT for 3 s switches to LINK UART and reboots: the way back to
 * the USB console from LINK USB mode (the USB port is a host there). */
static void boot_button_task(void *arg) {
    (void)arg;
    gpio_config_t c = {.pin_bit_mask = BIT64(BOOT_BUTTON), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&c);
    int held = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        held = gpio_get_level(BOOT_BUTTON) ? 0 : held + 1;
        if (held == 30) {
            ESP_LOGW(TAG, "BOOT held: LINK UART, rebooting");
            P = S;
            P.link = LINK_UART;
            settings_save();
            esp_restart();
        }
    }
}

#endif

void app_main(void) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    settings_load();
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    if (CONSOLE_ON_UART || S.link == LINK_UART) console_local_start(); /* on the S3, in LINK USB mode the port is the C5's host */
    e = eth_start();
    if (e != ESP_OK) ESP_LOGE(TAG, "Ethernet: %s", esp_err_to_name(e));
    e = c5_start();
    if (e != ESP_OK) ESP_LOGE(TAG, "C5 link: %s", esp_err_to_name(e));
    ESP_ERROR_CHECK(server_start());
    led_start();
    beep_start();
#ifdef BOOT_BUTTON
    xTaskCreate(boot_button_task, "boot", 2048, NULL, 2, NULL);
#endif
}
