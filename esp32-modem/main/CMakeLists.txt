idf_component_register(SRCS "wifi.c" "main.c" "http.c" "modem.c"
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_wifi esp_netif esp_driver_spi esp_driver_gpio nvs_flash esp_http_client
                       INCLUDE_DIRS "")
