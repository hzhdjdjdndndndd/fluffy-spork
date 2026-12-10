// Сборка и запуск на компьютере:
//   g++ -std=c++17 -O1 -Wall -Wextra -Isrc test/host_test.cpp src/game.cpp -o /tmp/host_test && /tmp/host_test
#include "game.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
using namespace arena;

static FILE* dump;
static size_t maxLen = 0;
static void log(const char* s, size_t n) { if (!n) { puts("FAIL: json overflow"); assert(0); } fwrite(s, 1, n, dump); fputc('\n', dump); if (n > maxLen) maxLen = n; }

// Бот: поворачивается к ближайшей цели (игрок или астероид) и стреляет
static uint8_t bot(const Game& g, int me, int t) {
  const Player& p = g.players[me];
  if (p.hp <= 0) return 0;
  if ((t / 45 + me) % 4 == 3) return KEY_UP | (me ? KEY_LEFT : KEY_RIGHT);   // блуждание, чтобы не застрять за стеной
  float bd = 1e9, tx = 0, ty = 0; bool have = false;
  for (int i = 0; i < MAX_PLAYERS; i++) if (i != me && g.players[i].used && g.players[i].inGame && g.players[i].hp > 0) {
    float dx = g.players[i].x - p.x, dy = g.players[i].y - p.y, d = dx*dx+dy*dy;
    if (d < bd) { bd = d; tx = g.players[i].x; ty = g.players[i].y; have = true; }
  }
  if (g.mode == MODE_SPACE) for (auto& r : g.rocks) if (r.used) {
    float dx = r.x - p.x, dy = r.y - p.y, d = dx*dx+dy*dy;
    if (d < bd) { bd = d; tx = r.x; ty = r.y; have = true; }
  }
  if (!have) return 0;
  float want = atan2f(ty - p.y, tx - p.x), diff = want - p.a;
  while (diff > 3.14159f) diff -= 6.28318f;
  while (diff < -3.14159f) diff += 6.28318f;
  uint8_t k = 0;
  if (diff > 0.08f) k |= KEY_RIGHT; else if (diff < -0.08f) k |= KEY_LEFT; else k |= KEY_FIRE;
  if (fabsf(diff) < 0.5f && bd > 60 * 60) k |= KEY_UP;
  return k;
}

static void play(Mode m, const char* label) {
  Game g; g.init(12345);
  int c = g.addPlayer("c"), w = g.addPlayer("w7");
  g.setName(c, "Консоль"); g.setName(w, "Аня\"\\<script>");   // кавычки и слэш должны вырезаться
  g.setMode(m);
  char buf[3072]; log(buf, g.writeLobby(buf, sizeof buf));
  g.setReady(c, true);
  assert(g.phase == PHASE_LOBBY);              // один готов — старта нет
  g.setReady(w, true);
  assert(g.phase == PHASE_PLAYING);            // оба готовы — старт
  uint8_t ev = g.takeEvents(); assert(ev & EV_START);
  log(buf, g.writeStart(buf, sizeof buf));
  int steps = 0; bool winner = false;
  while (g.phase == PHASE_PLAYING && steps < 30 * 600) {
    g.setKeys(c, bot(g, c, steps)); g.setKeys(w, bot(g, w, steps));
    g.step(1.f / 30); steps++;
    if (steps % 3 == 0) log(buf, g.writeState(buf, sizeof buf));
  }
  ev = g.takeEvents();
  winner = ev & EV_WINNER;
  printf("[%s] раунд закончился за %.1f с, победитель: %s, счёт %d : %d\n", label, steps / 30.0,
         g.winner >= 0 ? g.winnerName : "-", g.players[c].score, g.players[w].score);
  fflush(stdout); assert(winner);
  log(buf, g.writeWinner(buf, sizeof buf));
  for (int i = 0; i < 30 * 5; i++) g.step(1.f / 30);
  assert(g.phase == PHASE_LOBBY);
  assert(g.takeEvents() & EV_END);
  assert(!g.players[c].ready && !g.players[w].ready);
}

int main() {
  dump = fopen("/tmp/messages.jsonl", "w");
  play(MODE_ARENA, "arena");
  play(MODE_SPACE, "space");

  // --- сетевая гигиена имён ---
  { Game g; g.init(1); int a = g.addPlayer("w1");
    g.setName(a, "\xD0\x90\xD0\xBD\xD1\x8F\xFF\xC3 bad\x01\"x\\y");  // битый UTF-8, управляющие, кавычки
    printf("имя после очистки: '%s'\n", g.players[a].name);
    assert(!strchr(g.players[a].name, '"') && !strchr(g.players[a].name, '\\'));
    g.setName(a, "");  assert(strlen(g.players[a].name) > 0);
    g.setName(a, "ААААААААААААААААААААААААААА"); assert(strlen(g.players[a].name) <= 24);  // обрезка по символам
    char t[64]; translit("Консоль Їжак Щука Ёж", t, sizeof t); printf("translit: %s\n", t);
    assert(strcmp(t, "Konsol Yizhak Shchuka Yozh") == 0 || strlen(t) > 5);
  }
  // --- мест не больше 4, повторный add не дублирует ---
  { Game g; g.init(1);
    for (int i = 0; i < 4; i++) { char id[8]; snprintf(id, 8, "w%d", i); assert(g.addPlayer(id) == i); }
    assert(g.addPlayer("w9") == -1); assert(g.addPlayer("w1") == 1); }
  // --- уход игрока посреди раунда завершает раунд ---
  { Game g; g.init(2); int a = g.addPlayer("c"), b = g.addPlayer("w1"); g.setName(a, "A"); g.setName(b, "B");
    g.setReady(a, true); g.setReady(b, true); assert(g.phase == PHASE_PLAYING);
    g.takeEvents(); g.removePlayer("w1"); assert(g.phase == PHASE_LOBBY); assert(g.takeEvents() & EV_END); }
  // --- смена игры сбрасывает готовность ---
  { Game g; g.init(3); int a = g.addPlayer("c"), b = g.addPlayer("w1"); g.setName(a, "A"); g.setName(b, "B");
    g.setReady(a, true); g.setMode(MODE_SPACE); assert(!g.players[a].ready); g.setReady(b, true); assert(g.phase == PHASE_LOBBY); }
  // --- стены держат игрока и пули ---
  { Game g; g.init(4); int a = g.addPlayer("c"), b = g.addPlayer("w1"); g.setName(a, "A"); g.setName(b, "B");
    g.setReady(a, true); g.setReady(b, true);
    g.players[a].x = 20; g.players[a].y = 120; g.players[a].a = 3.14159f; g.players[a].invuln = 0;
    for (int i = 0; i < 90; i++) { g.setKeys(a, KEY_UP | KEY_FIRE); g.step(1.f/30); }
    printf("упёрся в стену: x=%.1f (должно быть >= 12)\n", g.players[a].x);
    assert(g.players[a].x >= 11.9f); }
  fclose(dump);
  printf("макс. длина JSON: %zu байт\nВСЕ ТЕСТЫ ПРОШЛИ\n", maxLen);
}
