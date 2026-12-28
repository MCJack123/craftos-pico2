#include <FreeRTOS.h>
#include <queue.h>
#include <stdlib.h>
extern "C" {
    #include <lua.h>
}
#include "event.hpp"

#define TABLE_END 0x20

static const char * wifi_security_names[] = {
    "Open",
    "WEP",
    "WPA (Personal)",
    "WPA (Personal)",
    "WPA2 (Personal)",
    "WPA2 (Personal)",
    "WPA/WPA2 (Personal)",
    "WPA/WPA2 (Personal)",
    "WPA3 (Personal)",
    "WPA3 (Personal)",
    "Unsupported",
    "Unsupported",
    "WPA2/WPA3 (Personal)",
    "WPA2/WPA3 (Personal)",
    "Unsupported",
    "Unsupported",
};

static QueueHandle_t queue = NULL;

void event_push(const event_t* event) {
    if (queue == NULL) {queue = xQueueCreate(256, sizeof(event_t)); vQueueAddToRegistry(queue, "events");}
    xQueueSend(queue, event, 0);
}

BaseType_t event_push_isr(const event_t* event) {
    if (queue == NULL) {queue = xQueueCreate(256, sizeof(event_t)); vQueueAddToRegistry(queue, "events");}
    BaseType_t should_yield = pdFALSE;
    xQueueSendFromISR(queue, event, &should_yield);
    return should_yield;
}

void event_wait(event_t* event) {
    if (queue == NULL) {queue = xQueueCreate(256, sizeof(event_t)); vQueueAddToRegistry(queue, "events");}
    xQueueReceive(queue, event, portMAX_DELAY);
}

void event_flush(void) {
    xQueueReset(queue);
}

static void decode_value(lua_State *L, uint8_t** ptr) {
    int t = *(*ptr)++;
    switch (t) {
        case LUA_TBOOLEAN:
            lua_pushboolean(L, *(*ptr)++);
            break;
        case LUA_TNUMBER: {
            union {
                double d;
                struct {
                    uint32_t a;
                    uint32_t b;
                } i;
            } num;
            num.i.a = (*ptr)[0] | ((*ptr)[1] << 8) | ((*ptr)[2] << 16) | ((*ptr)[3] << 24);
            num.i.b = (*ptr)[4] | ((*ptr)[5] << 8) | ((*ptr)[6] << 16) | ((*ptr)[7] << 24);
            lua_pushnumber(L, num.d);
            *ptr += 8;
            break;
        } case LUA_TSTRING: {
            size_t sz = (*ptr)[0] | ((*ptr)[1] << 8) | ((*ptr)[2] << 16) | ((*ptr)[3] << 24);
            lua_pushlstring(L, (char*)*ptr + 4, sz);
            *ptr += sz + 4;
            break;
        } case LUA_TTABLE:
            lua_newtable(L);
            while (**ptr != TABLE_END) {
                decode_value(L, ptr); // key
                decode_value(L, ptr); // value
                lua_settable(L, -3);
            }
            (*ptr)++;
            break;
        default: lua_pushnil(L); break;
    }
}

void event_pull(craftos_machine_t machine) {
    event_t ev;
    event_wait(&ev);
    switch (ev.type) {
        case EVENT_TYPE_KEY: craftos_event_key(machine, ev.key.keycode, ev.key.repeat); break;
        case EVENT_TYPE_KEY_UP: craftos_event_key_up(machine, ev.key.keycode); break;
        case EVENT_TYPE_CHAR: craftos_event_char(machine, ev.character.c); break;
        case EVENT_TYPE_TIMER: craftos_event_timer(machine, ev.timer.timerID); break;
        case EVENT_TYPE_DISK: craftos_machine_queue_event(machine, "disk", "z", ev.peripheral.side); break;
        case EVENT_TYPE_DISK_EJECT: craftos_machine_queue_event(machine, "disk_eject", "z", ev.peripheral.side); break;
        case EVENT_TYPE_SPEAKER_AUDIO_EMPTY: craftos_machine_queue_event(machine, "speaker_audio_empty", "z", ev.peripheral.side); break;
        case EVENT_TYPE_PERIPHERAL: craftos_machine_queue_event(machine, "peripheral", "z", ev.peripheral.side); break;
        case EVENT_TYPE_PERIPHERAL_DETACH: craftos_machine_queue_event(machine, "peripheral_detach", "z", ev.peripheral.side); break;
        case EVENT_TYPE_WIFI_CONNECT: craftos_machine_queue_event(machine, "wifi_connected", ""); break;
        case EVENT_TYPE_WIFI_DISCONNECT: craftos_machine_queue_event(machine, "wifi_disconnected", ""); break;
        case EVENT_TYPE_WIFI_SCAN: {
            lua_State *event = lua_newthread(machine->L);
            if (ev.wifi.networks == NULL) lua_pushnil(event);
            else {
                lua_createtable(event, 0, ev.wifi.networkCount);
                for (int i = 0; i < ev.wifi.networkCount; i++) {
                    lua_getfield(event, -1, ev.wifi.networks[i].ssid);
                    if (lua_isnil(event, -1)) {
                        lua_pop(event, 1);
                        lua_createtable(event, 0, 2);
                        lua_pushstring(event, wifi_security_names[ev.wifi.networks[i].security]);
                        lua_setfield(event, -2, "security");
                        lua_pushinteger(event, ev.wifi.networks[i].bars);
                        lua_setfield(event, -2, "bars");
                        lua_setfield(event, -2, ev.wifi.networks[i].ssid);
                    } else {
                        // I believe it is sorted by strength already, so it should be fine?
                        lua_pop(event, 1);
                    }
                }
            }
            craftos_machine_queue_event(machine, "wifi_scan", "v", event);
            lua_pop(machine->L, 1);
            break;
        } case EVENT_TYPE_MODEM_MESSAGE: {
            lua_State *event = lua_newthread(machine->L);
            uint8_t* ptr = ev.modem.payload;
            decode_value(event, &ptr);
            craftos_machine_queue_event(machine, "modem_message", "zHHvf", ev.modem.side, ev.modem.channel, ev.modem.replyChannel, event, ev.modem.distance);
            lua_pop(machine->L, 1);
            if (ev.modem.free_buf) free(ev.modem.free_buf);
            break;
        }
        case EVENT_TYPE_HTTP_SUCCESS: craftos_event_http_success(machine, ev.http.url, ev.http.handle); break;
        case EVENT_TYPE_HTTP_FAILURE: craftos_event_http_failure(machine, ev.http.url, ev.http.err); free(ev.http.err - 4); break;
        case EVENT_TYPE_WEBSOCKET_SUCCESS: craftos_event_websocket_success(machine, ev.ws.url, ev.ws.handle); break;
        case EVENT_TYPE_WEBSOCKET_FAILURE: craftos_event_websocket_failure(machine, ev.ws.url, ev.ws.err); free(ev.ws.err - 4); break;
        case EVENT_TYPE_WEBSOCKET_MESSAGE: craftos_event_websocket_message(machine, ev.ws.url, ev.ws.message.len, ev.ws.message.data, ev.ws.message.binary); free(ev.ws.message.data - 4); break;
        case EVENT_TYPE_WEBSOCKET_CLOSED: craftos_event_websocket_closed(machine, ev.ws.url, ev.ws.close.reason, ev.ws.close.code); free(ev.ws.close.reason - 6); break;
    }
}
