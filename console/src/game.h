// Игровая логика "Arena" и "Космос". Чистый C++, без Arduino —
// поэтому её можно проверять на компьютере (см. test/host_test.cpp).
// Класс НЕ потокобезопасен: снаружи оборачивайте в мьютекс.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace arena {

constexpr int    WORLD       = 240;
constexpr int    MAX_PLAYERS = 4;   // консоль + до 3 браузеров
constexpr int    MAX_BULLETS = 40;
constexpr int    MAX_ROCKS   = 16;
constexpr int    MAX_WALLS   = 8;
constexpr size_t NAME_BYTES  = 32;
constexpr size_t ID_BYTES    = 8;

enum Mode  : uint8_t { MODE_ARENA = 0, MODE_SPACE = 1 };
enum Phase : uint8_t { PHASE_LOBBY = 0, PHASE_PLAYING = 1, PHASE_OVER = 2 };
enum Key   : uint8_t { KEY_LEFT = 1, KEY_RIGHT = 2, KEY_UP = 4, KEY_FIRE = 8 };
enum Event : uint8_t { EV_LOBBY = 1, EV_START = 2, EV_WINNER = 4, EV_END = 8 };

struct Rect   { int16_t x, y, w, h; };
struct Player {
  bool used, joined, ready, inGame;
  char id[ID_BYTES];
  char name[NAME_BYTES];
  float x, y, vx, vy, a;
  int16_t hp, score;
  float invuln, respawn, cooldown;
  uint8_t keys;
};
struct Bullet { bool used; int8_t owner; float x, y, vx, vy, life; };
struct Rock   { bool used; uint8_t size; uint16_t id; float x, y, vx, vy; };  // size 1..3

struct Game {
  Mode  mode;
  Phase phase;
  Player players[MAX_PLAYERS];
  Bullet bullets[MAX_BULLETS];
  Rock   rocks[MAX_ROCKS];
  Rect   walls[MAX_WALLS];
  int    wallCount;
  uint16_t rockSeq;
  uint32_t rng;
  float  overTimer;
  int8_t winner;
  char   winnerName[NAME_BYTES];
  uint8_t events;

  void init(uint32_t seed);

  // --- игроки / лобби ---
  int  addPlayer(const char* id);          // слот или -1
  void removePlayer(const char* id);
  int  find(const char* id) const;
  void setName(int slot, const char* name);  // делает игрока "вошедшим" в лобби
  void setReady(int slot, bool ready);
  void setMode(Mode m);
  void setKeys(int slot, uint8_t keys);
  int  joinedCount() const;
  int  goal() const { return mode == MODE_ARENA ? 10 : 30; }

  // --- симуляция ---
  void    step(float dt);
  uint8_t takeEvents();

  // --- JSON для браузера (возвращают длину, 0 = не влезло) ---
  size_t writeLobby(char* buf, size_t cap) const;
  size_t writeStart(char* buf, size_t cap) const;
  size_t writeState(char* buf, size_t cap) const;
  size_t writeWinner(char* buf, size_t cap) const;

 private:
  float  rnd();
  void   tryStart();
  void   startGame();
  void   endToLobby();
  void   placePlayer(int slot, int spawnIdx);
  bool   hitsWall(float x, float y, float r) const;
  void   spawnRock(uint8_t size, float x, float y, bool edge);
  int    aliveCount() const;
  void   stepPlayer(int i, float dt);
  void   stepBullets(float dt);
  void   stepRocks(float dt);
  void   damage(int victim, int16_t dmg);
  void   checkWin();
};

// Кириллица -> латиница (на экране консоли нет русского шрифта)
void translit(const char* in, char* out, size_t cap);

}  // namespace arena
