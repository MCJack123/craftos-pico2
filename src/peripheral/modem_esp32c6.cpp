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
#include <semphr.h>
#include <stdlib.h>
#include <craftos.h>
#include <esp_loader.h>
#include <esp_loader_stubs.h>
#include <pi_pico_port.h>
#include <string.h>
#include <pico/stdio.h>
#include <pico/stdio_uart.h>
#include <pico/aon_timer.h>
#include <sfe_pico_alloc.h>
#include "../drivers/screen.hpp"

#define TABLE_END 0x20

extern "C" {
    extern const unsigned char esp32_modem_firmware[];
    extern const unsigned int esp32_modem_firmware_len;
    extern const unsigned char esp32_modem_bootloader_firmware[];
    extern const unsigned int esp32_modem_bootloader_firmware_len;
    extern const unsigned char esp32_modem_partition_firmware[];
    extern const unsigned int esp32_modem_partition_firmware_len;
}
extern craftos_machine_t machine;
extern TaskHandle_t mainTask;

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
static SemaphoreHandle_t spi_sem, event_sem;
static TaskHandle_t event_task;
static uint16_t open_channels[128] = {0};
static uint8_t num_open_channels = 0;

extern const char * esp32c6_get_url(uint32_t id);

static size_t esp32c6_do_cmd2(uint8_t cmd, uint8_t * out, size_t out_sz, uint8_t ** in, uint8_t * cmd_out) {
    xSemaphoreTake(spi_sem, portMAX_DELAY);
    uint8_t msgid = nextCmd++;
    uint8_t cmdbuf[6] = {cmd, msgid, (out_sz) & 0xFF, (out_sz >> 8) & 0xFF, (out_sz >> 16) & 0xFF, (out_sz >> 24) & 0xFF};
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
    if (cmdbuf[1] != msgid || (cmd != ESP32_MODEM_CMD_GET_EVENT && cmdbuf[0] != cmd)) {
        xSemaphoreGive(spi_sem);
        return (size_t)-1;
    }
    if (cmd_out) *cmd_out = cmdbuf[0];
    uint32_t in_sz = (cmdbuf[2]) | (cmdbuf[3] << 8) | (cmdbuf[4] << 16) | (cmdbuf[5] << 24);
    if (in_sz >= 0x100000) {
        xSemaphoreGive(spi_sem);
        return (size_t)-1;
    }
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
    xSemaphoreGive(spi_sem);
    vTaskDelay(pdMS_TO_TICKS(50));
    return in_sz;
}

size_t esp32c6_do_cmd(uint8_t cmd, uint8_t * out, size_t out_sz, uint8_t ** in) {
    return esp32c6_do_cmd2(cmd, out, out_sz, in, NULL);
}

static void check_size(uint8_t** start, uint8_t** end, uint8_t** ptr, size_t cap) {
    if (*ptr + cap >= *end) {
        uint8_t* newptr = (uint8_t*)sfe_mem_realloc(*start, *end - *start + cap + 1024);
        *end = newptr + (*end - *start + cap + 1024);
        *ptr = newptr + (*ptr - *start);
        *start = newptr;
    }
}

static void encode_value(lua_State *L, uint8_t** start, uint8_t** end, uint8_t** ptr) {
    int t = lua_type(L, -1);
    *(*ptr)++ = t;
    switch (t) {
        case LUA_TBOOLEAN:
            check_size(start, end, ptr, 2);
            *(*ptr)++ = lua_toboolean(L, -1);
            break;
        case LUA_TNUMBER: {
            check_size(start, end, ptr, 9);
            union {
                double d;
                struct {
                    uint32_t a;
                    uint32_t b;
                } i;
            } num;
            num.d = lua_tonumber(L, -1);
            *(*ptr)++ = (num.i.a >> 0) & 0xFF;
            *(*ptr)++ = (num.i.a >> 8) & 0xFF;
            *(*ptr)++ = (num.i.a >> 16) & 0xFF;
            *(*ptr)++ = (num.i.a >> 24) & 0xFF;
            *(*ptr)++ = (num.i.b >> 0) & 0xFF;
            *(*ptr)++ = (num.i.b >> 8) & 0xFF;
            *(*ptr)++ = (num.i.b >> 16) & 0xFF;
            *(*ptr)++ = (num.i.b >> 24) & 0xFF;
            break;
        } case LUA_TSTRING: {
            size_t sz;
            const char* str = lua_tolstring(L, -1, &sz);
            check_size(start, end, ptr, sz + 5);
            *(*ptr)++ = (sz >> 0) & 0xFF;
            *(*ptr)++ = (sz >> 8) & 0xFF;
            *(*ptr)++ = (sz >> 16) & 0xFF;
            *(*ptr)++ = (sz >> 24) & 0xFF;
            memcpy(*ptr, str, sz);
            *ptr += sz;
            break;
        } case LUA_TTABLE:
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                lua_pushvalue(L, -2); // key
                encode_value(L, start, end, ptr); // consume key
                encode_value(L, start, end, ptr); // consume value
            }
            check_size(start, end, ptr, 1);
            *(*ptr)++ = TABLE_END;
            break;
    }
    lua_pop(L, 1);
}

static int modem_open(lua_State *L) {
    lua_remove(L, 1);
    uint16_t channel = luaL_checkinteger(L, 1);
    if (num_open_channels == 128) return luaL_error(L, "Too many open channels");
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_MODEM_OPEN, (uint8_t*)&channel, 2, NULL) == -1) 
        return luaL_error(L, "Could not communicate with modem");
    open_channels[num_open_channels++] = channel;
    return 0;
}

static int modem_isOpen(lua_State *L) {
    lua_remove(L, 1);
    uint16_t channel = luaL_checkinteger(L, 1);
    for (int i = 0; i < num_open_channels; i++) {
        if (open_channels[i] == channel) {
            lua_pushboolean(L, true);
            return 1;
        }
    }
    lua_pushboolean(L, false);
    return 1;
}

static int modem_close(lua_State *L) {
    lua_remove(L, 1);
    uint16_t channel = luaL_checkinteger(L, 1);
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_MODEM_CLOSE, (uint8_t*)&channel, 2, NULL) == -1) 
        return luaL_error(L, "Could not communicate with modem");
    for (int i = 0; i < num_open_channels; i++) {
        if (open_channels[i] == channel) {
            for (int j = i + 1; j < num_open_channels; j++) open_channels[j-1] = open_channels[j];
            num_open_channels--;
            return 0;
        }
    }
    return 0;
}

static int modem_closeAll(lua_State *L) {
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_MODEM_CLOSE_ALL, NULL, 0, NULL) == -1) 
        return luaL_error(L, "Could not communicate with modem");
    num_open_channels = 0;
    return 0;
}

static int modem_transmit(lua_State *L) {
    lua_remove(L, 1);
    uint16_t channel = luaL_checkinteger(L, 1);
    uint16_t replyChannel = luaL_checkinteger(L, 2);
    luaL_checkany(L, 3);
    lua_settop(L, 3);
    uint8_t* enc = (uint8_t*)sfe_mem_malloc(1024);
    uint8_t* end = enc + 1024;
    uint8_t* ptr = enc + sizeof(esp32_modem_cmd_request_modem_transmit);
    encode_value(L, &enc, &end, &ptr);
    end = ptr;
    esp32_modem_cmd_request_modem_transmit * msg = (esp32_modem_cmd_request_modem_transmit *)enc;
    msg->channel = channel;
    msg->replyChannel = replyChannel;
    msg->payload_size = end - enc - sizeof(esp32_modem_cmd_request_modem_transmit *);
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_MODEM_TRANSMIT, enc, end - enc, NULL) == -1) 
        return luaL_error(L, "Could not communicate with modem");
    sfe_mem_free(enc);
    return 0;
}

static int modem_isWireless(lua_State *L) {
    lua_pushboolean(L, true);
    return 1;
}

static int wifi_status(lua_State *L) {
    esp32_modem_cmd_response_status * status = NULL;
    size_t status_sz = esp32c6_do_cmd(ESP32_MODEM_CMD_STATUS, NULL, 0, (uint8_t**)&status);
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
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_WIFI_SCAN, NULL, 0, NULL) == (size_t)-1) return luaL_error(L, "Could not communicate with modem");
    lua_pushboolean(L, true);
    return 1;
}

static int wifi_connect(lua_State *L) {
    lua_remove(L, 1);
    esp32_modem_cmd_request_wifi_connect req;
    strncpy(req.ssid, luaL_checkstring(L, 1), 33);
    strncpy(req.password, luaL_optstring(L, 2, ""), 33);
    strncpy(req.username, luaL_optstring(L, 3, ""), 33);
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_WIFI_CONNECT, (uint8_t*)&req, sizeof(req), NULL) == (size_t)-1) return luaL_error(L, "Could not communicate with modem");
    lua_pushboolean(L, true);
    return 1;
}

static int wifi_disconnect(lua_State *L) {
    if (esp32c6_do_cmd(ESP32_MODEM_CMD_WIFI_DISCONNECT, NULL, 0, NULL) == (size_t)-1) return luaL_error(L, "Could not communicate with modem");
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
        vTaskSuspend(mainTask);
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
        craftos_terminal_render(machine->term, FB_PTR, FB_WIDTH * 2, 16, 1, 1);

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
        craftos_terminal_render(machine->term, FB_PTR, FB_WIDTH * 2, 16, 1, 1);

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
            if ((offset & ((dfl_cfg.block_size << 1) - 1)) == 0) {
                snprintf(progress_buf, 4, "% 3d", offset * 90 / dfl_cfg.compressed_size + 10);
                craftos_terminal_write(machine->term, 48, machine->term->height-1, progress_buf, 3, 0xE1);
                craftos_terminal_render(machine->term, FB_PTR, FB_WIDTH * 2, 16, 1, 1);
            }
        }
        esp_loader_error_t e = esp_loader_flash_deflate_finish(&loader, &dfl_cfg);
        if (e != ESP_LOADER_SUCCESS) goto err;
        esp_loader_reset_target(&loader);
        progress_buf[0] = '1';
        progress_buf[1] = '0';
        progress_buf[2] = '0';
        craftos_terminal_write(machine->term, 48, machine->term->height-1, progress_buf, 3, 0xE1);
        craftos_terminal_render(machine->term, FB_PTR, FB_WIDTH * 2, 16, 1, 1);

        vTaskResume(mainTask);
        vTaskDelay(pdMS_TO_TICKS(2000));
        uint8_t * res = NULL;
        for (int i = 0; i < 10; i++) {
            res = NULL;
            size_t res_sz = esp32c6_do_cmd(ESP32_MODEM_CMD_GET_VERSION, NULL, 0, &res);
            if (res_sz == 2 && res[0] == ESP32_MODEM_VERSION_MAJOR && res[1] == ESP32_MODEM_VERSION_MINOR) break;
            if (i == 9 || (res_sz == 2 && (res[0] != ESP32_MODEM_VERSION_MAJOR || res[1] != ESP32_MODEM_VERSION_MINOR))) {
                if (res) free(res);
                goto err;
            }
            if (res) free(res);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }

        if (res) free(res);
        res = NULL;
        size_t res_sz = esp32c6_do_cmd(ESP32_MODEM_CMD_GET_TIME, NULL, 0, &res);
        if (res_sz == 8) {
            timespec ts = {.tv_sec = *(int64_t*)res, .tv_nsec = 0};
            aon_timer_set_time(&ts);
            settimeofday((timeval*)&ts, NULL);
        }
        if (res) free(res);
        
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
    while (true) {
        gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, false);
        vTaskDelay(pdMS_TO_TICKS(100));
        xSemaphoreTake(event_sem, portMAX_DELAY);
        gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, true);
        gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, false);
        if (!machine) continue;
        uint8_t * data = NULL;
        uint8_t cmd = 0;
        size_t data_sz = esp32c6_do_cmd2(ESP32_MODEM_CMD_GET_EVENT, NULL, 0, &data, &cmd);
        if (data_sz == (size_t)-1) continue;
        if (cmd >= 0x80 and cmd < ESP32_MODEM_EVENT_MAX) {
            event_t ev;
            switch (cmd) {
                case ESP32_MODEM_EVENT_WIFI_CONNECTED: ev.type = EVENT_TYPE_WIFI_CONNECT; break;
                case ESP32_MODEM_EVENT_WIFI_DISCONNECTED: ev.type = EVENT_TYPE_WIFI_DISCONNECT; break;
                case ESP32_MODEM_EVENT_WIFI_SCAN_RESULTS: {
                    ev.type = EVENT_TYPE_WIFI_SCAN;
                    ev.wifi.networkCount = data_sz / sizeof(esp32_modem_event_wifi_scan_result);
                    ev.wifi.networks = (wifi_network_t*)data;
                    data = NULL;
                    break;
                } case ESP32_MODEM_EVENT_MODEM_MESSAGE: {
                    esp32_modem_event_modem_message * msg = (esp32_modem_event_modem_message*)data;
                    ev.type = EVENT_TYPE_MODEM_MESSAGE;
#if defined(CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC) && CRAFTOS_PICO2_PERIPHERAL_LEFT_STATIC == 3
                    ev.modem.side = "left";
#elif defined(CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC) && CRAFTOS_PICO2_PERIPHERAL_RIGHT_STATIC == 3
                    ev.modem.side = "right";
#elif defined(CRAFTOS_PICO2_PERIPHERAL_TOP_STATIC) && CRAFTOS_PICO2_PERIPHERAL_TOP_STATIC == 3
                    ev.modem.side = "top";
#endif
                    ev.modem.channel = msg->channel;
                    ev.modem.replyChannel = msg->replyChannel;
                    ev.modem.distance = msg->distance;
                    ev.modem.payload_len = msg->payload_len;
                    ev.modem.payload = msg->payload;
                    ev.modem.free_buf = data;
                    data = NULL;
                    break;
                } case ESP32_MODEM_EVENT_HTTP_RESPONSE: {
                    esp32_modem_event_http_response * msg = (esp32_modem_event_http_response*)data;
                    ev.type = EVENT_TYPE_HTTP_SUCCESS;
                    ev.http.url = esp32c6_get_url(msg->request_id);
                    ev.http.handle = (void*)msg->request_id;
                    break;
                } case ESP32_MODEM_EVENT_HTTP_FAILURE: {
                    esp32_modem_event_http_websocket_failure * msg = (esp32_modem_event_http_websocket_failure*)data;
                    ev.type = EVENT_TYPE_HTTP_FAILURE;
                    ev.http.url = esp32c6_get_url(msg->request_id);
                    ev.http.err = msg->error;
                    data = NULL;
                    // TODO: clear URL after queueing event, will leak for now
                    break;
                } case ESP32_MODEM_EVENT_WEBSOCKET_CONNECTED: {
                    esp32_modem_event_websocket_connected * msg = (esp32_modem_event_websocket_connected*)data;
                    ev.type = EVENT_TYPE_WEBSOCKET_SUCCESS;
                    ev.ws.url = esp32c6_get_url(msg->socket_id);
                    ev.ws.handle = (void*)msg->socket_id;
                    break;
                } case ESP32_MODEM_EVENT_WEBSOCKET_FAILURE: {
                    esp32_modem_event_http_websocket_failure * msg = (esp32_modem_event_http_websocket_failure*)data;
                    ev.type = EVENT_TYPE_WEBSOCKET_FAILURE;
                    ev.ws.url = esp32c6_get_url(msg->request_id);
                    ev.ws.err = msg->error;
                    data = NULL;
                    // TODO: clear URL after queueing event, will leak for now
                    break;
                } case ESP32_MODEM_EVENT_WEBSOCKET_MESSAGE: {
                    esp32_modem_event_websocket_message * msg = (esp32_modem_event_websocket_message*)data;
                    ev.type = EVENT_TYPE_WEBSOCKET_MESSAGE;
                    ev.ws.url = esp32c6_get_url(msg->socket_id & 0x7FFFFFFF);
                    ev.ws.message.binary = msg->binary;
                    ev.ws.message.len = data_sz - 4;
                    ev.ws.message.data = data + 4;
                    data = NULL;
                    break;
                } case ESP32_MODEM_EVENT_WEBSOCKET_CLOSED: {
                    esp32_modem_event_websocket_closed * msg = (esp32_modem_event_websocket_closed*)data;
                    ev.type = EVENT_TYPE_WEBSOCKET_FAILURE;
                    ev.ws.url = esp32c6_get_url(msg->socket_id);
                    ev.ws.close.code = msg->code;
                    ev.ws.close.reason = (char*)data + 6;
                    data = NULL;
                    // TODO: clear URL after queueing event, will leak for now
                    break;
                } case ESP32_MODEM_EVENT_TIME_UPDATE: {
                    timespec ts = {.tv_sec = *(int64_t*)data, .tv_nsec = 0};
                    aon_timer_set_time(&ts);
                    settimeofday((timeval*)&ts, NULL);
                    ev.type = EVENT_TYPE_NONE;
                    break;
                }
                default: ev.type = EVENT_TYPE_NONE; break;
            }
            event_push(&ev);
        }
        if (data != NULL) free(data);
    }
}

static void modem_event_handler() {
    if (gpio_get_irq_event_mask(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ) & GPIO_IRQ_EDGE_RISE) {
        BaseType_t woke = pdFALSE;
        gpio_acknowledge_irq(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, GPIO_IRQ_EDGE_RISE);
        xSemaphoreGiveFromISR(event_sem, &woke);
        portYIELD_FROM_ISR(woke);
    }
}

static int _modem_open(bool right, void** userp_out) {
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_MISO, GPIO_FUNC_SPI);
    gpio_init(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS);
    gpio_init(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ);
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, false);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_CS, true);
    gpio_set_pulls(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, true, false);
    gpio_add_raw_irq_handler(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, modem_event_handler);
    gpio_init(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST);
    gpio_set_dir(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, true);
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, false);
    spi_init(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 10000000);
    spi_set_format(CRAFTOS_PICO2_MODEM_ESP32C6_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    spi_sem = xSemaphoreCreateMutex();
    event_sem = xSemaphoreCreateBinary();
    xTaskCreate(_modem_event_handler, "modem_evt", 2048, NULL, configMAX_PRIORITIES-1, &event_task);
    gpio_set_irq_enabled(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, GPIO_IRQ_EDGE_RISE, true);
    gpio_acknowledge_irq(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_IRQ, GPIO_IRQ_EDGE_RISE);
    irq_set_enabled(IO_IRQ_BANK0, true);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_put(CRAFTOS_PICO2_MODEM_ESP32C6_PIN_RST, true);
    vTaskDelay(pdMS_TO_TICKS(2000));
    //return write_firmware(); // DEBUG
    uint8_t * res = NULL;
    for (int i = 0; i < 10; i++) {
        size_t res_sz = esp32c6_do_cmd(ESP32_MODEM_CMD_GET_VERSION, NULL, 0, &res);
        if (res_sz == 2 && res[0] == ESP32_MODEM_VERSION_MAJOR && res[1] == ESP32_MODEM_VERSION_MINOR) break;
        if (res != NULL) free(res);
        if (i == 9 || (res_sz == 2 && (res[0] != ESP32_MODEM_VERSION_MAJOR || res[1] != ESP32_MODEM_VERSION_MINOR))) return write_firmware();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (res != NULL) free(res);
    res = NULL;
    size_t res_sz = esp32c6_do_cmd(ESP32_MODEM_CMD_GET_TIME, NULL, 0, &res);
    if (res_sz == 8) {
        timespec ts = {.tv_sec = *(int64_t*)res, .tv_nsec = 0};
        aon_timer_set_time(&ts);
        settimeofday((timeval*)&ts, NULL);
    }
    if (res) free(res);
    return 0;
}

static void _modem_close(void* userp) {
    vTaskDelete(event_task);
}

static const luaL_Reg peripheral_methods[] = {
    {"scan", wifi_scan},
    {"status", wifi_status},
    {"connect", wifi_connect},
    {"disconnect", wifi_disconnect},
    {"open", modem_open},
    {"isOpen", modem_isOpen},
    {"close", modem_close},
    {"closeAll", modem_closeAll},
    {"transmit", modem_transmit},
    {"isWireless", modem_isWireless},
    {NULL, NULL}
};

struct peripheral peripheral_modem = {
    {"modem", "wifi", NULL},
    peripheral_methods,
    _modem_open,
    _modem_close
};

#endif
