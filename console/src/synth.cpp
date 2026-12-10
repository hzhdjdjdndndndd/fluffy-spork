#include "synth.h"
#include "sfx.h"
#include <math.h>
#include <string.h>

namespace synth {
namespace {

// ---------------------------------------------------------------- описание звуков
const uint8_t SQ = 0, TR = 1, NZ = 2, SN = 3;       // форма волны
struct Note {
  uint16_t f0, f1;     // частота в начале и в конце ноты, Гц (0 = пауза). Для шума — скорость «зерна»
  uint16_t ms;
  uint8_t  wave, vol;  // vol 0..100
  uint8_t  sustain;    // 0: громкость плавно падает всю ноту; 1: держится 70 % ноты и затухает в конце
};
struct Sound { const Note* t[2]; uint8_t n[2]; };    // до двух дорожек играют одновременно (тон + шум)

Sound table[sfx::COUNT];
#define LEN(a) ((uint8_t)(sizeof(a) / sizeof((a)[0])))
#define DEF1(id, A)    do { table[sfx::id].t[0] = A; table[sfx::id].n[0] = LEN(A); } while (0)
#define DEF2(id, A, B) do { DEF1(id, A); table[sfx::id].t[1] = B; table[sfx::id].n[1] = LEN(B); } while (0)

// меню
const Note s_menuMove[]   = {{880, 880, 35, SQ, 40, 0}};
const Note s_menuOk[]     = {{660, 660, 50, SQ, 45, 1}, {990, 990, 90, SQ, 45, 0}};
const Note s_ready[]      = {{523, 523, 60, SQ, 40, 1}, {784, 784, 110, SQ, 40, 0}};
const Note s_roundStart[] = {{440, 440, 90, SQ, 45, 1}, {554, 554, 90, SQ, 45, 1}, {659, 659, 170, SQ, 45, 0}};
const Note s_win[]        = {{523, 523, 110, SQ, 45, 1}, {659, 659, 110, SQ, 45, 1}, {784, 784, 110, SQ, 45, 1}, {1046, 1046, 340, SQ, 45, 0}};
const Note s_lose[]       = {{392, 392, 170, TR, 55, 1}, {330, 330, 170, TR, 55, 1}, {262, 262, 360, TR, 55, 0}};
// Pong
const Note s_paddle[]     = {{520, 520, 45, SQ, 45, 0}};
const Note s_pwall[]      = {{300, 300, 35, SQ, 35, 0}};
const Note s_pointUp[]    = {{660, 660, 70, SQ, 40, 1}, {880, 880, 120, SQ, 40, 0}};
const Note s_pointDown[]  = {{330, 200, 240, SQ, 40, 0}};
// бой
const Note s_shotA[]      = {{1500, 250, 110, SQ, 38, 0}};
const Note s_shotB[]      = {{5000, 5000, 35, NZ, 30, 0}};
const Note s_enemyShot[]  = {{700, 150, 150, SQ, 30, 0}};
const Note s_hitA[]       = {{2500, 2500, 60, NZ, 45, 0}};
const Note s_hitB[]       = {{300, 120, 60, TR, 40, 0}};
const Note s_boomA[]      = {{1800, 600, 280, NZ, 55, 0}};
const Note s_boomB[]      = {{160, 50, 280, TR, 55, 0}};
const Note s_bigA[]       = {{1500, 200, 650, NZ, 70, 0}};
const Note s_bigB[]       = {{110, 35, 650, TR, 70, 0}};
const Note s_hurtA[]      = {{220, 110, 190, SQ, 50, 0}};
const Note s_hurtB[]      = {{1200, 600, 120, NZ, 35, 0}};
const Note s_pickup[]     = {{660, 660, 50, SQ, 40, 1}, {990, 990, 50, SQ, 40, 1}, {1320, 1320, 100, SQ, 40, 0}};
const Note s_wave[]       = {{392, 392, 90, SQ, 40, 1}, {523, 523, 90, SQ, 40, 1}, {784, 784, 210, SQ, 40, 0}};
const Note s_painA[]      = {{420, 250, 130, SQ, 40, 0}};
const Note s_painB[]      = {{900, 500, 90, NZ, 25, 0}};
const Note s_dieA[]       = {{300, 60, 480, SQ, 50, 0}};
const Note s_dieB[]       = {{900, 300, 480, NZ, 35, 0}};
const Note s_fireA[]      = {{180, 420, 220, TR, 35, 0}};
const Note s_fireB[]      = {{600, 300, 200, NZ, 28, 0}};
const Note s_rockA[]      = {{1200, 500, 160, NZ, 50, 0}};
const Note s_rockB[]      = {{140, 70, 160, TR, 45, 0}};
// гонки
const Note s_beep[]       = {{880, 880, 120, SQ, 45, 1}};
const Note s_go[]         = {{1320, 1320, 380, SQ, 50, 0}};
const Note s_lap[]        = {{988, 988, 70, SQ, 40, 1}, {1319, 1319, 220, SQ, 40, 0}};
const Note s_nitroA[]     = {{500, 2500, 450, NZ, 35, 0}};
const Note s_nitroB[]     = {{200, 600, 450, SQ, 25, 0}};
const Note s_bumpA[]      = {{900, 400, 80, NZ, 45, 0}};
const Note s_bumpB[]      = {{150, 80, 80, TR, 40, 0}};

void buildTable() {
  memset(table, 0, sizeof table);
  DEF1(MENU_MOVE, s_menuMove); DEF1(MENU_OK, s_menuOk); DEF1(READY, s_ready);
  DEF1(ROUND_START, s_roundStart); DEF1(WIN, s_win); DEF1(LOSE, s_lose);
  DEF1(PONG_PADDLE, s_paddle); DEF1(PONG_WALL, s_pwall); DEF1(POINT_UP, s_pointUp); DEF1(POINT_DOWN, s_pointDown);
  DEF2(SHOT, s_shotA, s_shotB); DEF1(SHOT_ENEMY, s_enemyShot);
  DEF2(HIT, s_hitA, s_hitB); DEF2(BOOM, s_boomA, s_boomB); DEF2(BOOM_BIG, s_bigA, s_bigB);
  DEF2(HURT, s_hurtA, s_hurtB); DEF1(PICKUP, s_pickup); DEF1(WAVE, s_wave);
  DEF2(MONSTER_PAIN, s_painA, s_painB); DEF2(MONSTER_DIE, s_dieA, s_dieB);
  DEF2(FIREBALL, s_fireA, s_fireB); DEF2(ROCK_BREAK, s_rockA, s_rockB);
  DEF1(BEEP, s_beep); DEF1(GO, s_go); DEF1(LAP, s_lap);
  DEF2(NITRO, s_nitroA, s_nitroB); DEF2(BUMP, s_bumpA, s_bumpB);
}

// ---------------------------------------------------------------- голоса
const int NVOICES = 8;
struct Voice {
  const Note* notes;     // nullptr = голос свободен
  uint8_t n, idx;
  uint32_t phase, noise;
  int32_t val;           // текущее значение шума
  uint32_t total, left;  // длина текущей ноты и сколько осталось, в сэмплах
};

int16_t sine[256];
Voice voices[NVOICES];
int master = 40;
uint32_t noiseSeed = 0x1234567u;

// engine
int   engTarget = 0;
float engFreq = 40.f, engAmp = 0.f;
uint32_t engPhase = 0;

const uint32_t PH_PER_HZ = (uint32_t)(4294967296.0 / SAMPLE_RATE + 0.5);   // приращение фазы на 1 Гц

void startNote(Voice& v) {
  const Note& nt = v.notes[v.idx];
  v.total = v.left = (uint32_t)nt.ms * SAMPLE_RATE / 1000;
  if (v.total == 0) v.total = v.left = 1;
}

inline int32_t waveSample(Voice& v, uint8_t wave, uint32_t inc) {
  uint32_t old = v.phase;
  v.phase += inc;
  switch (wave) {
    case SQ: return (v.phase >> 31) ? 22000 : -22000;
    case TR: { int32_t p = (int32_t)(v.phase >> 16); return (p < 32768 ? p * 2 - 32768 : (65535 - p) * 2 - 32768) * 3 / 4; }
    case NZ:
      if (v.phase < old) {                                    // фаза переполнилась — берём новое «зерно» шума
        v.noise ^= v.noise << 13; v.noise ^= v.noise >> 17; v.noise ^= v.noise << 5;
        v.val = (int32_t)(int16_t)(v.noise >> 16) * 3 / 4;
      }
      return v.val;
    default: return sine[v.phase >> 24];
  }
}

}  // namespace

void init(int masterVolume) {
  master = masterVolume < 0 ? 0 : (masterVolume > 100 ? 100 : masterVolume);
  buildTable();
  for (int i = 0; i < 256; i++) sine[i] = (int16_t)(sinf(i * 6.2831853f / 256.f) * 22000.f);
  memset(voices, 0, sizeof voices);
  for (int i = 0; i < NVOICES; i++) voices[i].noise = noiseSeed + i * 7919u;
  engTarget = 0; engAmp = 0; engFreq = 40; engPhase = 0;
}

void trigger(int id) {
  if (id <= sfx::NONE || id >= sfx::COUNT) return;
  const Sound& s = table[id];
  for (int k = 0; k < 2; k++) {
    if (!s.t[k]) continue;
    int pick = -1; uint32_t best = 0xFFFFFFFFu;
    for (int i = 0; i < NVOICES; i++) {                        // свободный голос, иначе — тот, что скоро закончит
      if (!voices[i].notes) { pick = i; break; }
      uint32_t rem = voices[i].left + (voices[i].n - voices[i].idx - 1) * 2000u;
      if (rem < best) { best = rem; pick = i; }
    }
    Voice& v = voices[pick];
    v.notes = s.t[k]; v.n = s.n[k]; v.idx = 0; v.phase = 0; v.val = 0;
    startNote(v);
  }
}

void setEngine(int level) { engTarget = level < 0 ? 0 : (level > 255 ? 255 : level); }

int activeVoices() {
  int n = 0;
  for (int i = 0; i < NVOICES; i++) if (voices[i].notes) n++;
  return n;
}

void render(int16_t* out, int frames) {
  for (int f = 0; f < frames; f++) {
    int32_t acc = 0;
    for (int i = 0; i < NVOICES; i++) {
      Voice& v = voices[i];
      if (!v.notes) continue;
      const Note& nt = v.notes[v.idx];
      if (nt.f0 || nt.f1) {                                     // не пауза
        uint32_t pos = v.total - v.left;
        int32_t freq = (int32_t)nt.f0 + ((int32_t)nt.f1 - (int32_t)nt.f0) * (int32_t)pos / (int32_t)v.total;
        int32_t amp = nt.vol;
        if (nt.sustain) { uint32_t tail = v.total * 3 / 10; if (v.left < tail) amp = amp * (int32_t)v.left / (int32_t)(tail ? tail : 1); }
        else amp = amp * (int32_t)v.left / (int32_t)v.total;
        if (pos < 12) amp = amp * (int32_t)pos / 12;            // короткое нарастание — без щелчка в начале
        int32_t w = waveSample(v, nt.wave, (uint32_t)freq * PH_PER_HZ);
        acc += w * amp / 100;
      }
      if (--v.left == 0) {
        if (++v.idx >= v.n) v.notes = nullptr; else startNote(v);
      }
    }
    // мотор: пила + прямоугольник, частота и громкость плавно «догоняют» цель
    if (engTarget > 0 || engAmp > 0.05f) {
      float tFreq = 38.f + engTarget * 0.55f, tAmp = engTarget > 0 ? 16.f + engTarget * 0.07f : 0.f;
      engFreq += (tFreq - engFreq) * 0.0015f;
      engAmp += (tAmp - engAmp) * 0.002f;
      engPhase += (uint32_t)(engFreq * PH_PER_HZ);
      int32_t saw = (int32_t)(engPhase >> 16) - 32768, sq = (engPhase >> 30) ? 9000 : -9000;
      acc += (int32_t)((saw * 2 / 5 + sq) * engAmp / 100.f);
    }
    acc = acc * master / 90;                                    // один голос на master=100 ≈ 70 % шкалы; сумма режется ограничителем
    if (acc > 32767) acc = 32767;
    if (acc < -32768) acc = -32768;
    out[f] = (int16_t)acc;
  }
}

}  // namespace synth
