// Одиночные игры консоли: Pong, Tanks, Doom-like (рейкастер), Racing (гонки сверху).
// Чистый C++11 без Arduino — логику и рисование можно проверять на компьютере (test/mini_test.cpp).
// Рисование идёт через абстрактный Gfx: в прошивке это обёртка над TFT_eSprite, в тесте — буфер в памяти.
#pragma once
#include <stdint.h>

namespace mini {

constexpr int W = 240, H = 240;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Ввод одного кадра. Стики уже нормированы в -1..1 с мёртвой зоной; lx/rx: вправо = +, ly/ry: вперёд (от себя) = +.
struct Pad {
  float lx, ly, rx, ry;
  bool a, b;          // нажаты: клик левого / правого стика
  bool aEdge, bEdge;  // нажатие именно в этом кадре
};

enum Align { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

struct Gfx {
  virtual ~Gfx() {}
  virtual void fillRect(int x, int y, int w, int h, uint16_t c) = 0;
  virtual void line(int x0, int y0, int x1, int y1, uint16_t c) = 0;
  virtual void fillTri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) = 0;
  virtual void fillCircle(int x, int y, int r, uint16_t c) = 0;
  // font: 1 = мелкий 6x8, 2 = средний 16 px, 4 = крупный 26 px (как в TFT_eSPI). bg == fg — прозрачный фон.
  virtual void text(const char* s, int x, int y, uint16_t fg, uint16_t bg, int font, int align) = 0;
};

class Solo {
 public:
  virtual ~Solo() {}
  virtual void reset(uint32_t seed) = 0;
  virtual void step(float dt, const Pad& pad) = 0;
  virtual void draw(Gfx& g) = 0;
  virtual bool over() const = 0;       // партия закончена (победа или поражение) — игра сама рисует итог
  virtual const char* name() const = 0;
};

constexpr int SOLO_COUNT = 4;
// 0 = Pong, 1 = Tanks, 2 = Doom, 3 = Racing. Возвращает статический объект (создавать/удалять не нужно).
Solo& solo(int index);

}  // namespace mini
