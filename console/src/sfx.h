// Звуковые события игр. Чистый C++11, без Arduino.
// Игровая логика (game.cpp, minigames.cpp) только вызывает sfx::emit(...) — что с этим делать, решает прошивка:
// в main.cpp -> audio::begin() подключает хуки к синтезатору и I2S. В тестах хуки не заданы, вызовы ничего не делают.
#pragma once

namespace sfx {

enum Id {
  NONE = 0,
  // меню
  MENU_MOVE, MENU_OK, READY, ROUND_START, WIN, LOSE,
  // Pong
  PONG_PADDLE, PONG_WALL, POINT_UP, POINT_DOWN,
  // стрельба и бой (Arena, Space, Tanks, Doom)
  SHOT, SHOT_ENEMY, HIT, BOOM, BOOM_BIG, HURT, PICKUP, WAVE,
  MONSTER_PAIN, MONSTER_DIE, FIREBALL, ROCK_BREAK,
  // Racing
  BEEP, GO, LAP, NITRO, BUMP,
  COUNT
};

struct Hooks {
  void (*play)(int id);        // разовый звук
  void (*engine)(int level);   // непрерывный звук мотора, level 0..255 (0 = тишина)
};

// Функция со static внутри: единственный экземпляр на всю программу без «inline-переменных» C++17
inline Hooks& hooks() { static Hooks h = {nullptr, nullptr}; return h; }
inline void emit(int id)      { if (hooks().play) hooks().play(id); }
inline void engine(int level) { if (hooks().engine) hooks().engine(level); }

}  // namespace sfx
