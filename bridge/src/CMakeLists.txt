idf_component_register(SRCS "main.c" "settings.c" "eth.c" "c5link.c" "server.c" "console.c" "led.c"
    INCLUDE_DIRS "."
    REQUIRES esp_app_format esp_driver_gpio esp_driver_rmt esp_driver_spi esp_driver_uart esp_driver_usb_serial_jtag
             esp_eth esp_netif esp_event lwip nvs_flash esp_timer esp_hw_support usb
             espressif__mdns espressif__usb_host_cdc_acm)
