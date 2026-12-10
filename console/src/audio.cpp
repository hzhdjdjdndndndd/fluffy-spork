// I2S-вывод. Старый драйвер driver/i2s.h (Arduino-ESP32 2.0.x / IDF 4.4).
// Одна задача (ядро 0) крутит цикл: взять события из очереди -> synth::render() -> i2s_write().
// i2s_write блокируется, пока DMA не освободит буфер, поэтому задача не жрёт процессор впустую.
#include "audio.h"
#include "config.h"
#include "sfx.h"

#if USE_AUDIO
#include <Arduino.h>
#include <driver/i2s.h>
#include "synth.h"

namespace audio {

static const i2s_port_t PORT = I2S_NUM_0;
static const int BLOCK = 128;                  // кадров за раз (≈5.8 мс при 22050 Гц)
static QueueHandle_t q = nullptr;
static volatile uint8_t engLevel = 0;
static bool running = false;

static void task(void*) {
  int16_t mono[BLOCK], stereo[BLOCK * 2];
  for (;;) {
    uint8_t id;
    while (xQueueReceive(q, &id, 0) == pdTRUE) synth::trigger(id);
    synth::setEngine(engLevel);
    synth::render(mono, BLOCK);
    for (int i = 0; i < BLOCK; i++) stereo[2 * i] = stereo[2 * i + 1] = mono[i];   // моно на оба канала
    size_t written = 0;
    i2s_write(PORT, stereo, sizeof stereo, &written, portMAX_DELAY);
  }
}

void play(int id) {
  if (running && id > 0 && id < sfx::COUNT) { uint8_t b = (uint8_t)id; xQueueSend(q, &b, 0); }
}
void engine(int level) { engLevel = (uint8_t)(level < 0 ? 0 : (level > 255 ? 255 : level)); }

void begin() {
  synth::init(SFX_VOLUME);
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = synth::SAMPLE_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  cfg.dma_buf_count = 6;
  cfg.dma_buf_len = BLOCK;                     // 6 x 128 кадров ≈ 35 мс задержки: достаточно, чтобы пережить паузы Wi-Fi
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;               // при нехватке данных — тишина, а не повтор последнего куска
  if (i2s_driver_install(PORT, &cfg, 0, nullptr) != ESP_OK) { Serial.println("I2S: driver install failed"); return; }
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_I2S_BCLK;
  pins.ws_io_num = PIN_I2S_LRC;
  pins.data_out_num = PIN_I2S_DIN;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(PORT, &pins) != ESP_OK) { Serial.println("I2S: set pin failed"); i2s_driver_uninstall(PORT); return; }
  i2s_zero_dma_buffer(PORT);
  q = xQueueCreate(16, sizeof(uint8_t));
  if (!q) return;
  running = true;
  xTaskCreatePinnedToCore(task, "audio", 4096, nullptr, 6, nullptr, 0);
  sfx::hooks().play = play;
  sfx::hooks().engine = engine;
  Serial.println("Audio: I2S ok");
}

}  // namespace audio

#else   // USE_AUDIO 0 — звук выключен, всё превращается в пустышки

namespace audio {
void begin() {}
void play(int) {}
void engine(int) {}
}  // namespace audio

#endif
