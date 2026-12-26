idf_component_register(SRCS "wifi.c" "main.c"
                       modem.c
                       PRIV_REQUIRES spi_flash
                       REQUIRES esp_wifi esp_netif esp_driver_spi esp_driver_gpio nvs_flash
                       INCLUDE_DIRS "")
