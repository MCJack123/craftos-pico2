#include <board/defs.h>
#include "peripheral.hpp"
#include "../drivers/audio.h"
#include "../event.hpp"
#include <FreeRTOS.h>
#include <task.h>
#include <stdlib.h>
#ifdef CRAFTOS_PICO2_SPEAKER_TLV320
#include "../drivers/tlv320dac3100.h"
#include <hardware/gpio.h>
#endif

struct speaker_state {
    audio_output_t output;
    bool isRight;
    TaskHandle_t task;
};

static void mixer_task(void* output) {
    while (true) {
        audio_mixer_step((audio_output_t)output);
        vTaskDelay(1);
    }
}

static void speaker_done(audio_output_t output, const uint8_t* samples, void* userp) {
    event_t event;
    event.type = EVENT_TYPE_SPEAKER_AUDIO_EMPTY;
    event.peripheral.side = userp ? "right" : "left";
    event_push(&event);
    free((void*)samples);
}

static int speaker_playAudio(lua_State *L) {
    speaker_state* speaker = (speaker_state*)lua_touserdata(L, 1);
    lua_remove(L, 1);
    luaL_checktype(L, 1, LUA_TTABLE);
    double volume = luaL_optnumber(L, 2, 1);
    size_t len = lua_rawlen(L, 1);
    if (len == 0 || len > 131072) luaL_error(L, "bad argument #1 (table too big)");
    if (!audio_has_unused_source(speaker->output)) {
        lua_pushboolean(L, false);
        return 1;
    }
    uint8_t *buf = (uint8_t*)malloc(len); /* needs to be DMA-able */
    if (buf == NULL) luaL_error(L, "out of memory");
    for (size_t i = 0; i < len; i++) {
        lua_rawgeti(L, 1, i + 1);
        if (!lua_isnumber(L, -1)) {
            free(buf);
            luaL_error(L, "bad argument #1 (index %d is not a number)", i + 1);
        }
        lua_Integer n = lua_tointeger(L, -1);
        if (n < -128 || n > 127) {
            free(buf);
            luaL_error(L, "bad argument #1 (index %d out of range)", i + 1);
        }
        buf[i] = n + 128;
        lua_pop(L, 1);
    }
    int id = audio_play_once(speaker->output, buf, len, speaker_done, NULL); /* TODO: get side */
    if (id == -1) {
        free(buf);
        lua_pushboolean(L, false);
        return 1;
    }
    audio_source_set_volume(speaker->output, id, volume * 256);
    lua_pushboolean(L, true);
    return 1;
}

static int speaker_stop(lua_State *L) {
    audio_source_stop(((speaker_state*)lua_touserdata(L, 1))->output, -1);
    return 0;
}

#ifdef CRAFTOS_PICO2_SPEAKER_TLV320

void init_tlv320() {
    static tlv320dac3100_t dac_inst;
    gpio_set_function(CRAFTOS_PICO2_SPEAKER_TLV320_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(CRAFTOS_PICO2_SPEAKER_TLV320_PIN_SCL, GPIO_FUNC_I2C);
    i2c_init(CRAFTOS_PICO2_SPEAKER_TLV320_I2C, 400000);
    tlv320_init(&dac_inst, CRAFTOS_PICO2_SPEAKER_TLV320_I2C, 0x18);
    tlv320_set_codec_interface(&dac_inst, TLV320DAC3100_FORMAT_I2S, TLV320DAC3100_DATA_LEN_16, false, false);
    tlv320_set_codec_clock_input(&dac_inst, TLV320DAC3100_CODEC_CLKIN_PLL);
    tlv320_set_pll_clock_input(&dac_inst, TLV320DAC3100_PLL_CLKIN_BCLK);
    tlv320_set_pll_values(&dac_inst, 1, 8, 8, 0);
    tlv320_set_ndac(&dac_inst, true, 8);
    tlv320_set_mdac(&dac_inst, true, 2);
    tlv320_set_dosr(&dac_inst, 128);
    tlv320_power_pll(&dac_inst, true);
    tlv320_set_dac_data_path(&dac_inst, true, true, TLV320_DAC_PATH_NORMAL, TLV320_DAC_PATH_NORMAL, TLV320_VOLUME_STEP_1SAMPLE);
    tlv320_configure_analog_inputs(&dac_inst, TLV320_DAC_ROUTE_MIXER, TLV320_DAC_ROUTE_MIXER, false, false, false, true);
    tlv320_set_dac_volume_control(&dac_inst, false, false, TLV320_VOL_INDEPENDENT);
    tlv320_set_channel_volume(&dac_inst, false, 0);
    tlv320_set_channel_volume(&dac_inst, true, 0);
    tlv320_enable_speaker(&dac_inst, true);
    tlv320_configure_spk_pga(&dac_inst, TLV320_SPK_GAIN_24DB, true);
    tlv320_set_spk_volume(&dac_inst, true, 0);
    tlv320_configure_headphone_driver(&dac_inst, true, true, TLV320_HP_COMMON_1_50V, false);
    tlv320_set_hpl_volume(&dac_inst, true, 60);
    tlv320_set_hpr_volume(&dac_inst, true, 60);
    tlv320_configure_hpl_pga(&dac_inst, 0, true);
    tlv320_configure_hpr_pga(&dac_inst, 0, true);
    tlv320_set_channel_volume(&dac_inst, false, 24.0);
    tlv320_set_channel_volume(&dac_inst, true, 24.0);
}

#endif

static speaker_state states[2];

static int speaker_open(bool right, void** userp_out) {
    speaker_state * speaker = &states[right ? 1 : 0];
    *userp_out = speaker;
    speaker->output = NULL;
#ifdef CRAFTOS_PICO2_SPEAKER_TLV320
    init_tlv320();
#endif
#if defined(CRAFTOS_PICO2_SPEAKER_PWM)
    speaker->output = audio_init_pwm(right ? CRAFTOS_PICO2_PERIPHERAL_RIGHT_CS : CRAFTOS_PICO2_PERIPHERAL_LEFT_CS, 48000);
#elif defined(CRAFTOS_PICO2_SPEAKER_I2S)
    speaker->output = audio_init_i2s(CRAFTOS_PICO2_SPEAKER_I2S_PIN_DAT, CRAFTOS_PICO2_SPEAKER_I2S_PIN_BCLK, CRAFTOS_PICO2_SPEAKER_I2S_PIN_WS, 48000);
#endif
    if (speaker->output == NULL) return -1;
    speaker->isRight = right;
    xTaskCreate(mixer_task, "speaker", 512, speaker->output, 4, &speaker->task);
    return 0;
}

static void speaker_close(void* userp) {
    speaker_state * speaker = (speaker_state*)userp;
    vTaskDelete(speaker->task);
    audio_close(speaker->output);
}

static const luaL_Reg speaker_lib[] = {
    {"playAudio", speaker_playAudio},
    {"stop", speaker_stop},
    {NULL, NULL}
};

struct peripheral peripheral_speaker = {
    {"speaker", NULL},
    speaker_lib,
    speaker_open,
    speaker_close
};
