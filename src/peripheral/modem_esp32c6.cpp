#include <board/defs.h>
#ifdef CRAFTOS_PICO2_MODEM_ESP32C6

#include "peripheral.hpp"
#include "../event.hpp"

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
    lua_pushnil(L);
    return 1;
}

static int wifi_scan(lua_State *L) {
    lua_pushboolean(L, false);
    return 1;
}

static int wifi_connect(lua_State *L) {
    lua_pushboolean(L, false);
    return 1;
}

static int wifi_disconnect(lua_State *L) {
    lua_pushboolean(L, false);
    return 1;
}

static int modem_open(bool right, void** userp_out) {
    return -1;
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
