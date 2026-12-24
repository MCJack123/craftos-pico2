#include <board/defs.h>
#ifdef CRAFTOS_PICO2_MODEM_ESP32C6

#include "peripheral.hpp"
#include "../event.hpp"
#include <hardware/gpio.h>
#include <hardware/spi.h>
#include <hardware/uart.h>
#include <esp32-modem.h>
#include <FreeRTOS.h>
#include <task.h>
#include <stdlib.h>
#include <craftos.h>
#include <esp_loader.h>
#include <esp_loader_stubs.h>
#include <pi_pico_port.h>
#include <string.h>
#include <pico/stdio.h>
#include <pico/stdio_uart.h>
#include "../drivers/screen.hpp"

extern "C" {
    extern const unsigned char esp32_modem_firmware[];
    extern const unsigned int esp32_modem_firmware_len;
    extern const unsigned char esp32_modem_bootloader_firmware[];
    extern const unsigned int esp32_modem_bootloader_firmware_len;
    extern const unsigned char esp32_modem_partition_firmware[];
    extern const unsigned int esp32_modem_partition_firmware_len;
}
extern craftos_machine_t machine;

static const char* const wifi_security_names[] = {
    "Open",
    "WEP",
    "WPA (Personal)",
    "WPA2 (Personal)",
    "WPA/WPA2 (Personal)",
    "WPA2 (Enterprise)",
    "WPA3 (Personal)",
    "WPA2/WPA3 (Personal)",
    "Open (Secure)",
    "WPA3 (192-bit)"
};

static uint8_t nextCmd = 0;

static size_t do_cmd(uint8_t cmd, uint8_t * out, size_t out_sz, uint8_t ** in) {
    uint8_t cmdbuf[6] = {cmd, nextCmd++, (out_sz) & 0xFF, (out_sz >> 8) & 0xFF, (out_sz >> 16) & 0xFF, (out_sz >> 24) & 0xFF};
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
    busy_wait_at_least_cycles(2400);
    spi_write_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, cmdbuf, 6);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    if (out_sz) {
        vTaskDelay(pdMS_TO_TICKS(50));
        gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
        busy_wait_at_least_cycles(2400);
        spi_write_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, out, out_sz);
        gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    }
    vTaskDelay(pdMS_TO_TICKS(250));
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
    busy_wait_at_least_cycles(2400);
    spi_read_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 0, cmdbuf, 6);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    /* TODO: check ID */
    if (cmdbuf[0] != cmd) return (size_t)-1;
    uint32_t in_sz = (cmdbuf[2]) | (cmdbuf[3] << 8) | (cmdbuf[4] << 16) | (cmdbuf[5] << 24);
    if (in_sz >= 0x100000) return (size_t)-1;
    if (in_sz) {
        uint8_t * dummy = NULL;
        if (in == NULL) in = &dummy;
        *in = (uint8_t*)malloc(in_sz);
        vTaskDelay(pdMS_TO_TICKS(50));
        gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
        busy_wait_at_least_cycles(2400);
        spi_read_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 0, *in, in_sz);
        gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
        if (in == &dummy) free(*in);
    }
    return in_sz;
}

static int modem_open(lua_State *L) {
    lua_remove(L, 1);
    return 0;
}

static int modem_isOpen(lua_State *L) {
    lua_remove(L, 1);
    return 0;
}

static int modem_close(lua_State *L) {
    lua_remove(L, 1);
    return 0;
}

static int modem_closeAll(lua_State *L) {

    return 0;
}

static int modem_transmit(lua_State *L) {
    lua_remove(L, 1);
    return 0;
}

static int modem_isWireless(lua_State *L) {
    lua_pushboolean(L, true);
    return 1;
}

static int wifi_status(lua_State *L) {
    esp32_modem_cmd_response_status * status = NULL;
    size_t status_sz = do_cmd(ESP32_MODEM_CMD_STATUS, NULL, 0, (uint8_t**)&status);
    if (status_sz != sizeof(esp32_modem_cmd_response_status)) {
        if (status != NULL) free(status);
        return luaL_error(L, "Could not communicate with modem");
    }
    if (status->ssid[0]) {
        lua_createtable(L, 0, 4);
        lua_pushstring(L, status->ssid);
        lua_setfield(L, -2, "network");
        lua_pushinteger(L, status->bars);
        lua_setfield(L, -2, "bars");
        lua_pushliteral(L, "802.11");
        if (status->mode == 'c') lua_pushliteral(L, "ac");
        else if (status->mode == 'x') lua_pushliteral(L, "ax");
        else if (status->mode == 'e') lua_pushliteral(L, "be");
        else lua_pushlstring(L, &status->mode, 1);
        lua_concat(L, 2);
        lua_setfield(L, -2, "mode");
        if (status->security <= ESP32_MODEM_WIFI_SECURITY_WPA3_192BIT) lua_pushstring(L, wifi_security_names[status->security]);
        else lua_pushliteral(L, "unknown");
        lua_setfield(L, -2, "security");
    } else lua_pushnil(L);
    return 1;
}

static int wifi_scan(lua_State *L) {
    lua_pushboolean(L, false);
    return 1;
}

static int wifi_connect(lua_State *L) {
    lua_remove(L, 1);
    esp32_modem_cmd_request_wifi_connect req;
    strncpy(req.ssid, luaL_checkstring(L, 1), 33);
    strncpy(req.password, luaL_optstring(L, 2, ""), 33);
    strncpy(req.username, luaL_optstring(L, 3, ""), 33);
    if (do_cmd(ESP32_MODEM_CMD_WIFI_CONNECT, (uint8_t*)&req, sizeof(req), NULL) == (size_t)-1) return luaL_error(L, "Could not communicate with modem");
    lua_pushboolean(L, true);
    return 1;
}

static int wifi_disconnect(lua_State *L) {
    if (do_cmd(ESP32_MODEM_CMD_WIFI_DISCONNECT, NULL, 0, NULL) == (size_t)-1) return luaL_error(L, "Could not communicate with modem");
    lua_pushboolean(L, true);
    return 1;
}

static int write_firmware() {
    while (machine == NULL) vTaskDelay(1);
    craftos_terminal_write_literal(machine->term, 0, machine->term->height-1, " Updating modem firmware, please wait...          0% ", 0xE1);
    stdio_deinit_all();

    {
        pi_pico_port_t port = {
            .port = {.ops = &pi_pico_uart_ops},
            .uart_inst = CRAFTOS_PICO2_MODEM_ESP32C6_UART,
            .baudrate = 115200,
            .uart_rx_pin_num = CRAFTOS_PICO2_MODEM_ESP32C6_PIN_UART_RX,
            .uart_tx_pin_num = CRAFTOS_PICO2_MODEM_ESP32C6_PIN_UART_TX,
            .reset_pin_num = CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST,
            .boot_pin_num = CRAFTOS_PICO2_MODEM_ESP32C6_PIN_BOOT,
            .dont_initialize_peripheral = false
        };
        esp_loader_t loader;
        if (esp_loader_init_serial(&loader, &port.port) != ESP_LOADER_SUCCESS) goto err;
        esp_loader_connect_args_t connect_args = ESP_LOADER_CONNECT_DEFAULT();
        if (esp_loader_connect_with_stub(&loader, &connect_args) != ESP_LOADER_SUCCESS) goto err;
        char progress_buf[4] = {' ', ' ', '0', 0};

        esp_loader_flash_cfg_t flash_cfg = {
            .offset = 0x0,
            .image_size = esp32_modem_bootloader_firmware_len,
            .block_size = 4096
        };
        if (esp_loader_flash_start(&loader, &flash_cfg) != ESP_LOADER_SUCCESS) goto err;
        size_t offset = 0;
        while (offset < flash_cfg.image_size) {
            size_t chunk = MIN(flash_cfg.block_size, flash_cfg.image_size - offset);
            if (esp_loader_flash_write(&loader, &flash_cfg, (void *)(esp32_modem_bootloader_firmware + offset), chunk) != ESP_LOADER_SUCCESS) goto err;
            offset += chunk;
        }
        if (esp_loader_flash_finish(&loader, &flash_cfg) != ESP_LOADER_SUCCESS) goto err;
        progress_buf[2] = '5';
        craftos_terminal_write(machine->term, 48, machine->term->height-1, progress_buf, 3, 0xE1);
        craftos_terminal_render(machine->term, framebuffer, FB_WIDTH * 2, 16, 1, 1);

        flash_cfg.offset = 0x8000;
        flash_cfg.image_size = esp32_modem_partition_firmware_len;
        if (esp_loader_flash_start(&loader, &flash_cfg) != ESP_LOADER_SUCCESS) goto err;
        offset = 0;
        while (offset < flash_cfg.image_size) {
            size_t chunk = MIN(flash_cfg.block_size, flash_cfg.image_size - offset);
            if (esp_loader_flash_write(&loader, &flash_cfg, (void *)(esp32_modem_partition_firmware + offset), chunk) != ESP_LOADER_SUCCESS) goto err;
            offset += chunk;
        }
        if (esp_loader_flash_finish(&loader, &flash_cfg) != ESP_LOADER_SUCCESS) goto err;
        progress_buf[1] = '1';
        progress_buf[2] = '0';
        craftos_terminal_write(machine->term, 48, machine->term->height-1, progress_buf, 3, 0xE1);
        craftos_terminal_render(machine->term, framebuffer, FB_WIDTH * 2, 16, 1, 1);

        esp_loader_flash_deflate_cfg_t dfl_cfg = {
            .offset = 0x10000,
            .image_size = strtoul((const char*)esp32_modem_firmware, NULL, 16),
            .compressed_size = esp32_modem_firmware_len - 9,
            .block_size = 4096
        };
        if (esp_loader_flash_deflate_start(&loader, &dfl_cfg) != ESP_LOADER_SUCCESS) goto err;
        offset = 0;
        while (offset < dfl_cfg.compressed_size) {
            size_t chunk = MIN(dfl_cfg.block_size, dfl_cfg.compressed_size - offset);
            if (esp_loader_flash_deflate_write(&loader, &dfl_cfg, (void *)(esp32_modem_firmware + 9 + offset), chunk) != ESP_LOADER_SUCCESS) goto err;
            offset += chunk;
            if ((offset & ((dfl_cfg.block_size << 2) - 1)) == 0) {
                snprintf(progress_buf, 4, "% 3d", offset * 90 / dfl_cfg.compressed_size + 10);
                craftos_terminal_write(machine->term, 48, machine->term->height-1, progress_buf, 3, 0xE1);
                craftos_terminal_render(machine->term, framebuffer, FB_WIDTH * 2, 16, 1, 1);
            }
        }
        esp_loader_error_t e = esp_loader_flash_deflate_finish(&loader, &dfl_cfg);
        if (e != ESP_LOADER_SUCCESS) goto err;
        esp_loader_reset_target(&loader);
        progress_buf[0] = '1';
        progress_buf[1] = '0';
        progress_buf[2] = '0';
        craftos_terminal_write(machine->term, 48, machine->term->height-1, progress_buf, 3, 0xE1);
        craftos_terminal_render(machine->term, framebuffer, FB_WIDTH * 2, 16, 1, 1);

        vTaskDelay(pdMS_TO_TICKS(2000));
        uint8_t * res;
        for (int i = 0; i < 10; i++) {
            size_t res_sz = do_cmd(ESP32_MODEM_CMD_GET_VERSION, NULL, 0, &res);
            if (res_sz == 2 && res[0] == ESP32_MODEM_VERSION_MAJOR && res[1] == ESP32_MODEM_VERSION_MINOR) break;
            if (i == 9) goto err;
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        
        stdio_init_all();
        craftos_terminal_write_literal(machine->term, 0, machine->term->height-1, "                                                     ", 0xF0);
        return 0;
    }

err:
    stdio_init_all();
    craftos_terminal_write_literal(machine->term, 0, machine->term->height-1, " Modem update failed. Wi-Fi is unavailable.          ", 0xE1);
    vTaskDelay(pdMS_TO_TICKS(5000));
    craftos_terminal_write_literal(machine->term, 0, machine->term->height-1, "                                                     ", 0xF0);
    return -1;
}

static void _modem_event_handler(void*) {
    uint8_t cmd[6] = {0};
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
    busy_wait_at_least_cycles(2400);
    spi_write_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, cmd, 6);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    busy_wait_at_least_cycles(2400);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
    busy_wait_at_least_cycles(2400);
    spi_read_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 0, cmd, 6);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    if (cmd[0]) {
        uint8_t * data = NULL;
        uint32_t data_sz = cmd[2] | (cmd[3] << 8) | (cmd[3] << 16) | (cmd[3] << 24);
        if (data_sz) {
            data = (uint8_t*)malloc(data_sz);
            busy_wait_at_least_cycles(2400);
            gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, false);
            busy_wait_at_least_cycles(2400);
            spi_read_blocking(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 0, data, data_sz);
            gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
        }
        // TODO: event parsing
        if (data != NULL) free(data);
    }
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, true);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, false);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, false);
    vTaskDelete(NULL);
}

static void modem_event_handler() {
    if (gpio_get_irq_event_mask(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ) & GPIO_IRQ_EDGE_RISE) {
        gpio_acknowledge_irq(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, GPIO_IRQ_EDGE_RISE);
        xTaskCreate(_modem_event_handler, "modem_evt", 2048, NULL, configMAX_PRIORITIES-1, NULL);
    }
}

static int modem_open(bool right, void** userp_out) {
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, GPIO_FUNC_SIO);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, GPIO_FUNC_SIO);
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, false);
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    gpio_set_pulls(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, true, false);
    gpio_add_raw_irq_handler(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, modem_event_handler);
    gpio_set_irq_enabled(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, GPIO_FUNC_SIO);
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, true);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, false);
    spi_init(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 10000000);
    spi_set_format(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, true);
    vTaskDelay(pdMS_TO_TICKS(2000));
    return write_firmware(); // DEBUG
    uint8_t * res = NULL;
    for (int i = 0; i < 10; i++) {
        size_t res_sz = do_cmd(ESP32_MODEM_CMD_GET_VERSION, NULL, 0, &res);
        if (res_sz == 2 && res[0] == ESP32_MODEM_VERSION_MAJOR && res[1] == ESP32_MODEM_VERSION_MINOR) break;
        if (res != NULL) free(res);
        if (i == 9) return write_firmware();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (res != NULL) free(res);
    return 0;
}

static void modem_close(void* userp) {

}

static const luaL_Reg peripheral_methods[] = {
    {"scan", wifi_scan},
    {"status", wifi_status},
    {"connect", wifi_connect},
    {"disconnect", wifi_disconnect},
    {NULL, NULL}
};

struct peripheral peripheral_modem = {
    {"modem", "wifi", NULL},
    peripheral_methods,
    modem_open,
    modem_close
};

#endif
