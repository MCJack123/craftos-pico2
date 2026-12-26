/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <sdkconfig.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <driver/spi_slave.h>
#include <driver/gpio.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <esp_log.h>
#include <esp_event.h>
#include "esp32-modem.h"
#include "wifi.h"
#include "modem.h"

#define TX_FLAG_TYPE_MASK 0x03
#define TX_FLAG_TYPE_MSG 0x01
#define TX_FLAG_TYPE_DATA 0x02
#define TX_FLAG_TYPE_OUT 0x03
#define TX_FLAG_FREE_TX 0x04
#define TX_FLAG_FREE_RX 0x08
#define TX_FLAG_ALLOC 0x10

#define CHECK_CALL(call, msg) if ((err = call) != ESP_OK) {ESP_LOGW(TAG, msg ": %s (%d)", esp_err_to_name(err), err);}
#define CHECK_CALLW(call, msg) if ((err = call) != ESP_OK) {ESP_LOGW(TAG, msg ": %s (%d)", esp_err_to_name(err), err); return 0;}
#define CHECK_CALLE(call, msg) if ((err = call) != ESP_OK) {ESP_LOGE(TAG, msg ": %s (%d)", esp_err_to_name(err), err); return err;}
#define CHECK_CALLP(call, msg) if ((err = call) != ESP_OK) {ESP_LOGE(TAG, "PANIC: " msg ": %s (%d)", esp_err_to_name(err), err); assert(false);}

ESP_EVENT_DEFINE_BASE(ESP32_MODEM_EVENT);

static DMA_ATTR uint8_t msg_recv_buf[8];
static DMA_ATTR uint8_t version_tx_buf[12] = {ESP32_MODEM_CMD_GET_VERSION, 0, 2, 0, 0, 0, 0, 0, ESP32_MODEM_VERSION_MAJOR, ESP32_MODEM_VERSION_MINOR, 0, 0};
static const char * TAG = "main";
static SemaphoreHandle_t spi_sem;

static spi_slave_transaction_t msg_transaction = {
    .tx_buffer = NULL,
    .rx_buffer = msg_recv_buf,
    .length = 48,
    .user = (void*)TX_FLAG_TYPE_MSG
};

static spi_slave_transaction_t version_transaction_1 = {
    .tx_buffer = version_tx_buf,
    .rx_buffer = NULL,
    .length = 48,
    .user = 0
};

static spi_slave_transaction_t version_transaction_2 = {
    .tx_buffer = version_tx_buf + 8,
    .rx_buffer = NULL,
    .length = 16,
    .user = 0
};

static spi_slave_transaction_t txbuf[8];
static uint8_t txbuf_used = 0;

static spi_slave_transaction_t * alloc_txbuf(uint32_t flags) {
    for (int i = 0; i < 8; i++) {
        if (!(txbuf_used & (1 << i))) {
            txbuf_used |= 1 << i;
            txbuf[i].user = (void*)((i << 5) | flags | TX_FLAG_ALLOC);
            return &txbuf[i];
        }
    }
    return NULL;
}

void queue_event(uint8_t * buf) {
    esp_event_post(ESP32_MODEM_EVENT, 0, &buf, 4, portMAX_DELAY);
}

/* buf must be heap_caps_malloc'd with DMA and two padding bytes after header */
static void send_message(uint8_t * buf) {
    uint32_t payload_len = buf[2] | (buf[3] << 8) | (buf[4] << 16) | (buf[5] << 24);
    spi_slave_transaction_t * a = alloc_txbuf(payload_len == 0 ? TX_FLAG_FREE_TX : 0);
    a->tx_buffer = buf;
    a->rx_buffer = NULL;
    a->length = 48;
    spi_slave_queue_trans(SPI2_HOST, a, portMAX_DELAY);
    if (payload_len > 0) {
        spi_slave_transaction_t * b = alloc_txbuf(TX_FLAG_FREE_TX | TX_FLAG_TYPE_OUT);
        b->tx_buffer = buf + 8;
        b->rx_buffer = NULL;
        b->length = payload_len * 8;
        spi_slave_queue_trans(SPI2_HOST, b, portMAX_DELAY);
    }
}

static void send_empty_response(uint8_t cmd, uint8_t id) {
    uint8_t * buf = heap_caps_malloc(8, MALLOC_CAP_DMA);
    buf[0] = cmd;
    buf[1] = id;
    buf[2] = buf[3] = buf[4] = buf[5] = 0;
    spi_slave_transaction_t * a = alloc_txbuf(TX_FLAG_FREE_TX);
    a->tx_buffer = buf;
    a->rx_buffer = NULL;
    a->length = 48;
    spi_slave_queue_trans(SPI2_HOST, a, portMAX_DELAY);
}

static void queue_param_tx(uint8_t* rx_buf) {
    uint32_t len = *(uint32_t*)(rx_buf + 2);
    void* buf = heap_caps_malloc(len + 4, MALLOC_CAP_DMA);
    spi_slave_transaction_t * tx = alloc_txbuf(TX_FLAG_TYPE_DATA | TX_FLAG_FREE_RX | (rx_buf[0] << 8) | (rx_buf[1] << 16));
    tx->tx_buffer = NULL;
    tx->rx_buffer = buf;
    tx->length = len * 8;
    spi_slave_queue_trans(SPI2_HOST, tx, portMAX_DELAY);
}

static void on_event_post(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    ESP_LOGV(TAG, "Taking semaphore for event");
    xSemaphoreTake(spi_sem, portMAX_DELAY);
    ESP_LOGV(TAG, "Queueing event transaction");
    send_message(*(uint8_t**)event_data);
    xSemaphoreGive(spi_sem);
    ESP_LOGV(TAG, "Waiting for IRQ accept");
    gpio_set_level(18, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    while (gpio_get_level(18)) vTaskDelay(1);
    ESP_LOGV(TAG, "IRQ done");
    gpio_set_level(18, 0);
}

IRAM_ATTR static void transaction_cb(spi_slave_transaction_t *tx) {
    esp_event_isr_post(ESP32_MODEM_EVENT, 1, &tx, sizeof(void*), NULL);
}

IRAM_ATTR static void pre_transaction_cb(spi_slave_transaction_t *tx) {
    if (((uintptr_t)tx->user & TX_FLAG_TYPE_MASK) == TX_FLAG_TYPE_MSG) {
        BaseType_t woke = pdFALSE;
        xSemaphoreGiveFromISR(spi_sem, &woke);
        portYIELD_FROM_ISR(woke);
    }
}

static void on_transaction(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    spi_slave_transaction_t *tx = *(spi_slave_transaction_t**)event_data;
    ESP_LOGD(TAG, "Received transaction: flags %04x, tx %p, rx %p, len %d/%d", (uintptr_t)tx->user, tx->tx_buffer, tx->rx_buffer, tx->trans_len, tx->length);
    esp_err_t err;
    int type = (uintptr_t)tx->user & TX_FLAG_TYPE_MASK;
    if (type == TX_FLAG_TYPE_MSG) {
        xSemaphoreTake(spi_sem, portMAX_DELAY);
        bool data = false;
        ESP_LOGD(TAG, "Initial message: %d id %d len %d", (int)((uint8_t*)tx->rx_buffer)[0], (int)((uint8_t*)tx->rx_buffer)[1], *(uint32_t*)((uint8_t*)tx->rx_buffer + 2));
        switch (((uint8_t*)tx->rx_buffer)[0]) {
            case ESP32_MODEM_CMD_GET_VERSION:
                CHECK_CALL(spi_slave_queue_trans(SPI2_HOST, &version_transaction_1, portMAX_DELAY), "Failed to queue response 1");
                CHECK_CALL(spi_slave_queue_trans(SPI2_HOST, &version_transaction_2, portMAX_DELAY), "Failed to queue response 2");
                break;
            case ESP32_MODEM_CMD_STATUS: {
                uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_cmd_response_status) + 8, MALLOC_CAP_DMA);
                buf[0] = ESP32_MODEM_CMD_STATUS;
                buf[1] = ((uint8_t*)tx->rx_buffer)[1];
                buf[2] = sizeof(struct esp32_modem_cmd_response_status);
                buf[3] = buf[4] = buf[5] = 0;
                wifi_status((wifi_status_t*)(buf + 8));
                send_message(buf);
                break;
            } case ESP32_MODEM_CMD_WIFI_SCAN:
                esp_wifi_scan_start(NULL, false);
                send_empty_response(ESP32_MODEM_CMD_WIFI_SCAN, ((uint8_t*)tx->rx_buffer)[1]);
                break;
            case ESP32_MODEM_CMD_WIFI_DISCONNECT:
                wifi_disconnect();
                send_empty_response(ESP32_MODEM_CMD_WIFI_DISCONNECT, ((uint8_t*)tx->rx_buffer)[1]);
                break;
            case ESP32_MODEM_CMD_MODEM_CLOSE_ALL:
                modem_closeAll();
                send_empty_response(ESP32_MODEM_CMD_MODEM_CLOSE_ALL, ((uint8_t*)tx->rx_buffer)[1]);
                break;
            case ESP32_MODEM_CMD_WIFI_CONNECT:
            case ESP32_MODEM_CMD_MODEM_OPEN:
            case ESP32_MODEM_CMD_MODEM_CLOSE:
            case ESP32_MODEM_CMD_MODEM_TRANSMIT:
            case ESP32_MODEM_CMD_HTTP_REQUEST:
            case ESP32_MODEM_CMD_WEBSOCKET_OPEN:
            case ESP32_MODEM_CMD_WEBSOCKET_SEND:
            case ESP32_MODEM_CMD_WEBSOCKET_GET_HEADERS:
            case ESP32_MODEM_CMD_WEBSOCKET_CLOSE:
                queue_param_tx(tx->rx_buffer);
                data = true;
                break;
            default:
                ESP_LOGW(TAG, "Unknown message type %d, skipping", (int)((uint8_t*)tx->rx_buffer)[0]);
                break;
        }
        if (!data) spi_slave_queue_trans(SPI2_HOST, &msg_transaction, portMAX_DELAY);
    } else if (type == TX_FLAG_TYPE_DATA) {
        switch (((uintptr_t)tx->user >> 8) & 0xFF) {
            case ESP32_MODEM_CMD_WIFI_CONNECT: {
                struct esp32_modem_cmd_request_wifi_connect * req = (struct esp32_modem_cmd_request_wifi_connect *)tx->rx_buffer;
                send_empty_response(ESP32_MODEM_CMD_WIFI_CONNECT, ((uintptr_t)tx->user >> 16) & 0xFF);
                wifi_connect(req->ssid, req->password, req->username);
                break;
            } case ESP32_MODEM_CMD_MODEM_OPEN:
              case ESP32_MODEM_CMD_MODEM_CLOSE: {
                struct esp32_modem_cmd_request_modem_open_close * req = (struct esp32_modem_cmd_request_modem_open_close *)tx->rx_buffer;
                send_empty_response(((uintptr_t)tx->user >> 8) & 0xFF, ((uintptr_t)tx->user >> 16) & 0xFF);
                ((((uintptr_t)tx->user >> 8) & 0xFF) == ESP32_MODEM_CMD_MODEM_OPEN ? modem_open : modem_close)(req->channel);
                break;
            } case ESP32_MODEM_CMD_MODEM_TRANSMIT: {
                struct esp32_modem_cmd_request_modem_transmit * req = (struct esp32_modem_cmd_request_modem_transmit *)tx->rx_buffer;
                send_empty_response(ESP32_MODEM_CMD_MODEM_TRANSMIT, ((uintptr_t)tx->user >> 16) & 0xFF);
                modem_transmit(req->channel, req->replyChannel, req->payload, req->payload_size);
                break;
            }
            default:
                ESP_LOGW(TAG, "Unimplemented message type %d, skipping", (int)((uint8_t*)tx->rx_buffer)[0]);
                break;
        }
        spi_slave_queue_trans(SPI2_HOST, &msg_transaction, portMAX_DELAY);
    }
    if ((uintptr_t)tx->user & TX_FLAG_ALLOC) txbuf_used &= ~(1 << (((uintptr_t)tx->user >> 5) & 7));
    if ((uintptr_t)tx->user & TX_FLAG_FREE_TX) heap_caps_free((uint8_t*)tx->tx_buffer - (type == TX_FLAG_TYPE_OUT ? 8 : 0));
    if ((uintptr_t)tx->user & TX_FLAG_FREE_RX) heap_caps_free((uint8_t*)tx->rx_buffer - (type == TX_FLAG_TYPE_OUT ? 8 : 0));
}

void app_main(void) {
    esp_err_t err;
    spi_bus_config_t spiconf = {
        .miso_io_num = 6,
        .mosi_io_num = 21,
        .sclk_io_num = 22,
        .flags = SPICOMMON_BUSFLAG_SLAVE | SPICOMMON_BUSFLAG_DUAL | SPICOMMON_BUSFLAG_SCLK
    };
    spi_slave_interface_config_t slaveconf = {
        .spics_io_num = 7,
        .queue_size = 32,
        .mode = 0,
        .flags = 0,
        .post_trans_cb = transaction_cb,
        .post_setup_cb = pre_transaction_cb
    };
    ESP_LOGI(TAG, "ESP32-MODEM starting");
    spi_sem = xSemaphoreCreateBinary();
    CHECK_CALLP(spi_slave_initialize(SPI2_HOST, &spiconf, &slaveconf, SPI_DMA_CH_AUTO), "Failed to initialize SPI slave");
    CHECK_CALLP(spi_slave_queue_trans(SPI2_HOST, &msg_transaction, portMAX_DELAY), "Failed to queue initial transaction");
    gpio_reset_pin(18);
    gpio_set_pull_mode(18, GPIO_PULLUP_ONLY);
    gpio_set_direction(18, GPIO_MODE_INPUT_OUTPUT_OD);
    gpio_set_level(18, 0);
    CHECK_CALLP(esp_event_loop_create_default(), "Failed to create event loop");
    CHECK_CALLP(esp_event_handler_register(ESP32_MODEM_EVENT, 0, on_event_post, NULL), "Failed to register event handler");
    CHECK_CALLP(esp_event_handler_register(ESP32_MODEM_EVENT, 1, on_transaction, NULL), "Failed to register event handler");
    err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // NVS partition was truncated and needs to be erased
        // Retry nvs_flash_init
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    CHECK_CALLP(err, "Could not initialize NVS");
    CHECK_CALLP(wifi_init(), "Failed to initialize Wi-Fi");
    ESP_LOGI(TAG, "Modem ready.");
    while (true) vTaskDelay(portMAX_DELAY);
}
