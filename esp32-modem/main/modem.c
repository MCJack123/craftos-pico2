#include <math.h>
#include <string.h>
#include <esp_crc.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <esp_log.h>
#include "esp32-modem.h"
#include "modem.h"

#define MODEM_ADDR 0xCCC28001UL

struct modem_80211_pkt {
    // 802.11
    uint16_t control;
    uint16_t duration;
    uint32_t dest_hi;
    uint16_t channel;
    uint8_t src[6];
    uint32_t filt_hi;
    uint16_t reply_channel;
    uint16_t seq;
    // message
    uint32_t id;
    uint32_t offset;
    uint32_t total_size;
    uint16_t size;
    uint8_t total_frags;
    int8_t tx_power;
    uint8_t data[];
} __packed;

struct modem_message_buf {
    uint32_t id;
    uint32_t size;
    struct modem_message_buf* next;
    uint8_t received_frags;
    uint8_t data[];
};

static const char * TAG = "modem";
static uint16_t open_channels[128] = {0};
static uint8_t num_open_channels = 0;
static struct modem_message_buf* modem_message_list = NULL;

extern void queue_event(uint8_t * buf);

static inline float get_distance(int8_t tx_power, int8_t rx_power, uint8_t channel) {
    float mwtx = pow10f(tx_power / 40.0f);
    float mwrx = pow10f(rx_power / 10.0f);
    float db = 10.0f * log10f(mwrx / mwtx);
    float freq = 2407.0f + channel * 5.0f;
    return pow10f((27.55f - 20.0f * log10f(freq) - db) / 20.0f);
}

static IRAM_ATTR void modem_cb(void* buf, wifi_promiscuous_pkt_type_t type) {
    assert(type == WIFI_PKT_DATA);
    wifi_promiscuous_pkt_t* pkt_buf = buf;
    struct modem_80211_pkt* pkt = (struct modem_80211_pkt*)pkt_buf->payload;
    if ((pkt->control & 0xFBFF) != 0x0208 || pkt->dest_hi != MODEM_ADDR || pkt->filt_hi != MODEM_ADDR) return;
    printf("Received potential message on channel %hu\n", pkt->channel);
    bool found = false;
    for (uint8_t i = 0; i < num_open_channels; i++) if (open_channels[i] == pkt->channel) {found = true; break;}
    if (!found) return;
    if (pkt->total_frags == 1) {
        // Skip list traversal; this is the only fragment
        printf("Received single message on channel %hu\n", pkt->channel);
        uint8_t* _buf = heap_caps_malloc(pkt->size + sizeof(struct esp32_modem_event_modem_message) + 8, MALLOC_CAP_DMA);
        struct esp32_modem_event_modem_message* msg = (struct esp32_modem_event_modem_message*)(_buf + 8);
        memcpy(msg->payload, pkt->data, pkt->size);
        _buf[0] = ESP32_MODEM_EVENT_MODEM_MESSAGE;
        *(uint32_t*)(_buf + 2) = pkt->size + sizeof(struct esp32_modem_event_modem_message);
        msg->channel = pkt->channel;
        msg->replyChannel = pkt->reply_channel;
        msg->distance = get_distance(pkt->tx_power, pkt_buf->rx_ctrl.rssi, pkt_buf->rx_ctrl.channel);
        msg->payload_len = pkt->size;
        queue_event(_buf);
        return;
    }
    struct modem_message_buf* list = modem_message_list;
    struct modem_message_buf** last_ptr = &modem_message_list;
    while (list) {
        if (list->id == pkt->id) {
            memcpy(list->data + pkt->offset, pkt->data, pkt->size);
            if (++list->received_frags == pkt->total_frags) {
                printf("Queueing message on channel %hu\n", pkt->channel);
                *last_ptr = list->next;
                uint8_t* _buf = heap_caps_malloc(list->size + sizeof(struct esp32_modem_event_modem_message) + 8, MALLOC_CAP_DMA);
                struct esp32_modem_event_modem_message* msg = (struct esp32_modem_event_modem_message*)(_buf + 8);
                memcpy(msg->payload, list->data, list->size);
                _buf[0] = ESP32_MODEM_EVENT_MODEM_MESSAGE;
                *(uint32_t*)(_buf + 2) = list->size + sizeof(struct esp32_modem_event_modem_message);
                msg->channel = pkt->channel;
                msg->replyChannel = pkt->reply_channel;
                msg->distance = get_distance(pkt->tx_power, pkt_buf->rx_ctrl.rssi, pkt_buf->rx_ctrl.channel);
                msg->payload_len = list->size;
                queue_event(_buf);
                heap_caps_free(list);
                return;
            }
        }
        last_ptr = &list->next;
        list = list->next;
    }
    ESP_LOGD(TAG, "Creating message on channel %hu with %hhu fragments\n", pkt->channel, pkt->total_frags);
    list = heap_caps_malloc(sizeof(struct modem_message_buf) + pkt->total_size, MALLOC_CAP_8BIT);
    list->id = pkt->id;
    list->size = pkt->total_size;
    list->received_frags = 1;
    memcpy(list->data + pkt->offset, pkt->data, pkt->size);
    list->next = modem_message_list;
    modem_message_list = list;
}

int modem_open(uint16_t channel) {
    if (modem_isOpen(channel)) return 0;
    if (num_open_channels == 128) return -1;
    open_channels[num_open_channels] = channel;
    if (num_open_channels++ == 0) {
        wifi_promiscuous_filter_t filter;
        filter.filter_mask = WIFI_PROMIS_FILTER_MASK_DATA;
        esp_wifi_set_promiscuous_filter(&filter);
        esp_wifi_set_promiscuous_rx_cb(modem_cb);
        esp_wifi_set_promiscuous(true);
    }
    return 0;
}

int modem_isOpen(uint16_t channel) {
    for (int i = 0; i < num_open_channels; i++)
        if (open_channels[i] == channel) return 1;
    return 0;
}

int modem_close(uint16_t channel) {
    for (int i = 0; i < num_open_channels; i++) {
        if (open_channels[i] == channel) {
            for (int j = i + 1; j < num_open_channels; j++) open_channels[j-1] = open_channels[j];
            if (--num_open_channels == 0) esp_wifi_set_promiscuous(false);
            return 0;
        }
    }
    return -1;
}

void modem_closeAll() {
    num_open_channels = 0;
    esp_wifi_set_promiscuous(false);
}

int modem_transmit(uint16_t channel, uint16_t replyChannel, uint8_t* enc, size_t len) {
    static uint8_t modem_buf[1450];
    static struct modem_80211_pkt* pkt = (struct modem_80211_pkt*)modem_buf;
    uint8_t* end = enc + len;
    uint8_t* ptr;
    int frag = 0;
    uint32_t id = esp_random();
    for (ptr = enc; ptr < end; ptr += 1400, frag++) {
        pkt->control = ptr + 1400 >= end ? 0x0208 : 0x0608;
        pkt->duration = 0x0000;
        pkt->dest_hi = MODEM_ADDR;
        pkt->channel = channel;
        esp_wifi_get_mac(WIFI_IF_STA, pkt->src);
        pkt->filt_hi = MODEM_ADDR;
        pkt->reply_channel = replyChannel;
        pkt->seq = frag & 0xF; // autoset
        pkt->id = id;
        pkt->offset = ptr - enc;
        pkt->total_size = end - enc;
        pkt->total_frags = pkt->total_size / 1400 + (pkt->total_size % 1400 ? 1 : 0);
        esp_wifi_get_max_tx_power(&pkt->tx_power);
        size_t sz = ptr + 1400 >= end ? end - ptr : 1400;
        pkt->size = sz;
        memcpy(pkt->data, ptr, sz);
        ESP_ERROR_CHECK(esp_wifi_80211_tx(WIFI_IF_STA, modem_buf, sizeof(struct modem_80211_pkt) + sz, true));
    }
    return 0;
}
