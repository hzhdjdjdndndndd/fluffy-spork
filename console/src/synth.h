// Мини-синтезатор для звуковых эффектов: прямоугольник / треугольник / шум / синус,
// частотная «горка» внутри ноты, огибающая, до 8 голосов, отдельный голос мотора.
// Чистый C++11 без Arduino — рендер в буфер, поэтому проверяется на компьютере (test/synth_test.cpp).
// НЕ потокобезопасен: все вызовы — из одной задачи (в прошивке это audioTask, см. audio.cpp).
#pragma once
#include <stdint.h>

namespace synth {

constexpr int SAMPLE_RATE = 22050;

void init(int masterVolume);              // 0..100
void trigger(int sfxId);                  // sfx::Id
void setEngine(int level);                // 0..255
void render(int16_t* mono, int frames);   // заполняет буфер (тишина, если ничего не играет)
int  activeVoices();

}  // namespace synth
