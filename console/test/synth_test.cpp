// Проверка синтезатора без железа:
//   g++ -std=gnu++11 -O1 -Wall -Wextra -Isrc test/synth_test.cpp src/synth.cpp -o /tmp/synth_test && /tmp/synth_test [папка_для_wav]
// Каждый звук рендерится в буфер: не пустой, не «залипает», не клиппит постоянно, заканчивается тишиной.
// С папкой в аргументе пишет /папка/sfx_<номер>.wav, мотор — engine.wav (можно послушать на компьютере).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>
#include "synth.h"
#include "sfx.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s (id=%d)\n", msg, id); fails++; } } while (0)

static void writeWav(const char* path, const std::vector<int16_t>& s) {
  FILE* f = fopen(path, "wb"); if (!f) return;
  uint32_t n = (uint32_t)s.size() * 2, sr = synth::SAMPLE_RATE, br = sr * 2, tmp;
  uint16_t t16;
  fwrite("RIFF", 1, 4, f); tmp = 36 + n; fwrite(&tmp, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
  tmp = 16; fwrite(&tmp, 4, 1, f); t16 = 1; fwrite(&t16, 2, 1, f); fwrite(&t16, 2, 1, f);
  fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); t16 = 2; fwrite(&t16, 2, 1, f); t16 = 16; fwrite(&t16, 2, 1, f);
  fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(s.data(), 2, s.size(), f); fclose(f);
}

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : nullptr;
  int id = 0;
  for (id = 1; id < sfx::COUNT; id++) {
    synth::init(60);
    synth::trigger(id);
    CHECK(synth::activeVoices() >= 1, "после trigger нет активных голосов");
    std::vector<int16_t> out;
    int16_t buf[128];
    int peak = 0, clipped = 0; long energy = 0;
    for (int b = 0; b < 22050 * 3 / 128 && synth::activeVoices(); b++) {
      synth::render(buf, 128);
      for (int i = 0; i < 128; i++) { int a = abs(buf[i]); if (a > peak) peak = a; if (a >= 32767) clipped++; energy += a; out.push_back(buf[i]); }
    }
    synth::render(buf, 128);
    CHECK(synth::activeVoices() == 0, "звук не закончился за 3 с");
    CHECK(peak > 1500, "звук практически беззвучен");
    CHECK(clipped == 0, "звук клиппит на громкости 60");
    CHECK(out.size() > 400 && out.size() < 22050 * 2, "длительность вне 20 мс..2 с");
    CHECK(abs(out.back()) < 600, "звук обрывается не на тишине (щелчок в конце)");
    CHECK(abs(out.front()) < 600, "звук начинается не с тишины (щелчок в начале)");
    printf("sfx %2d: %4d мс, пик %5d\n", id, (int)(out.size() * 1000 / synth::SAMPLE_RATE), peak);
    if (dir) { char p[256]; snprintf(p, sizeof p, "%s/sfx_%02d.wav", dir, id); writeWav(p, out); }
  }
  id = -1;
  // перегрузка: все звуки сразу — не падает, не выходит за диапазон int16 (проверяет ограничитель), потом затихает
  synth::init(100);
  for (int k = 1; k < sfx::COUNT; k++) synth::trigger(k);
  int16_t buf[128];
  for (int b = 0; b < 400; b++) synth::render(buf, 128);
  CHECK(synth::activeVoices() == 0, "голоса не освободились после перегрузки");
  // неверные id игнорируются
  synth::trigger(-5); synth::trigger(9999); synth::trigger(0);
  CHECK(synth::activeVoices() == 0, "неверный id запустил голос");
  // мотор: звучит, частота растёт с уровнем, после обнуления затихает
  synth::init(60);
  std::vector<int16_t> eng;
  auto zeroCross = [](const std::vector<int16_t>& v, size_t a, size_t b) { int z = 0; for (size_t i = a + 1; i < b; i++) if ((v[i - 1] < 0) != (v[i] < 0)) z++; return z; };
  int lowZ = 0, highZ = 0, peak = 0;
  synth::setEngine(30);
  for (int b = 0; b < 400; b++) { synth::render(buf, 128); for (int i = 0; i < 128; i++) eng.push_back(buf[i]); }
  lowZ = zeroCross(eng, eng.size() - 4000, eng.size());
  synth::setEngine(255);
  for (int b = 0; b < 800; b++) { synth::render(buf, 128); for (int i = 0; i < 128; i++) { eng.push_back(buf[i]); if (abs(buf[i]) > peak) peak = abs(buf[i]); } }
  highZ = zeroCross(eng, eng.size() - 4000, eng.size());
  printf("мотор: переходов через 0 за 4000 сэмплов: %d (idle) -> %d (полный газ), пик %d\n", lowZ, highZ, peak);
  CHECK(highZ > lowZ * 2, "частота мотора не растёт с уровнем");
  CHECK(peak > 1500 && peak < 20000, "громкость мотора вне разумного");
  synth::setEngine(0);
  for (int b = 0; b < 1500; b++) synth::render(buf, 128);
  int tail = 0; for (int i = 0; i < 128; i++) if (abs(buf[i]) > tail) tail = abs(buf[i]);
  CHECK(tail < 50, "мотор не затих после setEngine(0)");
  if (dir) { char p[256]; snprintf(p, sizeof p, "%s/engine.wav", dir); writeWav(p, eng); }
  printf(fails ? "ПРОВАЛЕНО: %d\n" : "OK\n", fails);
  return fails ? 1 : 0;
}
