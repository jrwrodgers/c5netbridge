/* GPL-3.0-or-later. See beep.h. Uses Espressif's esp_codec_dev (Apache-2.0)
 * for the ES8311. */
#include <math.h>
#include <string.h>
#include "board.h"
#include "beep.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "settings.h"

static const char *TAG = "beep";
static volatile uint32_t beeps;

uint32_t beep_count(void) { return beeps; }

#if HAVE_SPEAKER
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "es8311_codec.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"

#define RATE 16000
#define TONE_MS 100
#define GAP_MS 40
#define FADE_MS 5
#define FIXED_HZ 2000.0f
#define SEAT_BASE_HZ 1200.0f /* seat 1; each seat two semitones higher */

static esp_codec_dev_handle_t dev;
static QueueHandle_t q;
static bool ok;
static int vol_set = -1;

/* A queued request: seats with a pass, or a test tone (bit 8 set; low bits
 * the seat, 0xFF fixed). */
typedef uint16_t req_t;
#define REQ_TEST 0x100

static esp_err_t codec_init(void) {
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bc = {
        .i2c_port = -1,
        .sda_io_num = AUDIO_I2C_SDA,
        .scl_io_num = AUDIO_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t e = i2c_new_master_bus(&bc, &bus);
    if (e != ESP_OK) return e;

    i2s_chan_handle_t tx;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    cc.auto_clear = true; /* silence, not the last buffer again, when idle */
    e = i2s_new_channel(&cc, &tx, NULL);
    if (e != ESP_OK) return e;
    const i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = AUDIO_I2S_MCLK, .bclk = AUDIO_I2S_BCLK, .ws = AUDIO_I2S_WS,
                     .dout = AUDIO_I2S_DOUT, .din = I2S_GPIO_UNUSED},
    };
    e = i2s_channel_init_std_mode(tx, &sc);
    if (e != ESP_OK) return e;

    audio_codec_i2s_cfg_t ic = {.port = 0, .tx_handle = tx};
    const audio_codec_data_if_t *data_if = audio_codec_new_i2s_data(&ic);
    audio_codec_i2c_cfg_t ctl = {.port = 0, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = bus};
    const audio_codec_ctrl_if_t *ctrl_if = audio_codec_new_i2c_ctrl(&ctl);
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();
    if (!data_if || !ctrl_if || !gpio_if) return ESP_FAIL;
    es8311_codec_cfg_t es = {
        .ctrl_if = ctrl_if,
        .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = AUDIO_PA_EN,
        .pa_reverted = false,
        .master_mode = false,
        .use_mclk = true,
        .hw_gain = {.pa_voltage = 5.0f, .codec_dac_voltage = 3.3f},
    };
    const audio_codec_if_t *codec_if = es8311_codec_new(&es);
    if (!codec_if) return ESP_FAIL; /* no answer on I2C, e.g. */
    const esp_codec_dev_cfg_t dc = {.dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = codec_if, .data_if = data_if};
    dev = esp_codec_dev_new((esp_codec_dev_cfg_t *)&dc);
    if (!dev) return ESP_FAIL;
    esp_codec_dev_sample_info_t fs = {.bits_per_sample = 16, .channel = 2, .sample_rate = RATE};
    if (esp_codec_dev_open(dev, &fs) != ESP_CODEC_DEV_OK) return ESP_FAIL;
    return ESP_OK;
}

static void tone(float hz, int ms) {
    enum { CHUNK = RATE / 100 }; /* 10 ms of stereo samples per write */
    static int16_t buf[CHUNK * 2];
    const int total = RATE * ms / 1000, fade = RATE * FADE_MS / 1000;
    const float step = 2.0f * (float)M_PI * hz / RATE;
    for (int done = 0; done < total;) {
        int k = total - done < CHUNK ? total - done : CHUNK;
        for (int j = 0; j < k; j++) {
            int t = done + j;
            float env = 1.0f;
            if (t < fade) env = (float)t / fade; /* no click at either end */
            else if (total - t < fade) env = (float)(total - t) / fade;
            int16_t v = (int16_t)(sinf(step * t) * env * 30000.0f);
            buf[2 * j] = buf[2 * j + 1] = v;
        }
        esp_codec_dev_write(dev, buf, k * 2 * (int)sizeof(int16_t));
        done += k;
    }
}

static void silence(int ms) {
    static int16_t z[RATE / 100 * 2];
    for (int t = 0; t < ms; t += 10) esp_codec_dev_write(dev, z, sizeof(z));
}

static float seat_hz(int seat) {
    if (seat < 0 || S.beep_pitch != BEEP_PITCH_SEAT) return FIXED_HZ;
    return SEAT_BASE_HZ * powf(2.0f, (float)(2 * seat) / 12.0f);
}

static void beep_task(void *arg) {
    (void)arg;
    req_t r;
    for (;;) {
        if (xQueueReceive(q, &r, portMAX_DELAY) != pdTRUE) continue;
        if (vol_set != S.beep_vol) {
            vol_set = S.beep_vol;
            esp_codec_dev_set_out_vol(dev, vol_set);
        }
        if (r & REQ_TEST) {
            int seat = (r & 0xFF) == 0xFF ? -1 : (int)(r & 0xFF);
            tone(seat < 0 ? FIXED_HZ : SEAT_BASE_HZ * powf(2.0f, (float)(2 * seat) / 12.0f), TONE_MS);
            beeps++;
        } else {
            for (int s = 0; s < 8; s++) {
                if (!(r & (1u << s))) continue;
                tone(seat_hz(s), TONE_MS);
                silence(GAP_MS);
                beeps++;
            }
        }
        silence(20); /* push the tail out of the DMA buffers */
    }
}

void beep_start(void) {
    q = xQueueCreate(8, sizeof(req_t));
    esp_err_t e = q ? codec_init() : ESP_ERR_NO_MEM;
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "speaker: %s", esp_err_to_name(e));
        return;
    }
    ok = true;
    /* Below the forwarding (11) and network (10) tasks: never in their way. */
    xTaskCreate(beep_task, "beep", 4096, NULL, 3, NULL);
}

void beep_passes(uint8_t seats) {
    if (!ok || !seats || S.beep != BEEP_PASS) return;
    req_t r = seats;
    xQueueSend(q, &r, 0); /* full: drop it rather than wait */
}

void beep_test(int seat) {
    if (!ok) return;
    req_t r = (req_t)(REQ_TEST | (seat < 0 ? 0xFF : (seat & 7)));
    xQueueSend(q, &r, 0);
}

const char *beep_speaker(void) { return ok ? "ok" : "error"; }

#else

void beep_start(void) { (void)TAG; }
void beep_passes(uint8_t seats) { (void)seats; }
void beep_test(int seat) { (void)seat; }
const char *beep_speaker(void) { return "none"; }

#endif
