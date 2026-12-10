// Обёртка над Game для Python (только для тестов на компьютере)
#include "game.h"
#include <string.h>
using namespace arena;
static Game g;
extern "C" {
void g_init(unsigned seed){ g.init(seed); }
int  g_add(const char* id){ return g.addPlayer(id); }
void g_remove(const char* id){ g.removePlayer(id); }
int  g_find(const char* id){ return g.find(id); }
void g_name(int s, const char* n){ g.setName(s, n); }
void g_ready(int s, int r){ g.setReady(s, r); }
void g_mode(int m){ g.setMode((Mode)m); }
void g_keys(int s, int k){ g.setKeys(s, k); }
void g_step(float dt){ g.step(dt); }
int  g_events(){ return g.takeEvents(); }
int  g_phase(){ return g.phase; }
int  g_lobby(char* b, int n){ return (int)g.writeLobby(b, n); }
int  g_start(char* b, int n){ return (int)g.writeStart(b, n); }
int  g_state(char* b, int n){ return (int)g.writeState(b, n); }
int  g_winner(char* b, int n){ return (int)g.writeWinner(b, n); }
// позиции для бота: x,y,a,hp игрока s
void g_pos(int s, float* o){ auto& p = g.players[s]; o[0]=p.x; o[1]=p.y; o[2]=p.a; o[3]=p.hp; }
void g_target(int me, float* o){  // ближайший живой чужой игрок или астероид
  float bd = 1e9; o[0] = -1;
  auto& p = g.players[me];
  for (int i = 0; i < MAX_PLAYERS; i++) if (i != me && g.players[i].used && g.players[i].inGame && g.players[i].hp > 0) {
    float dx = g.players[i].x - p.x, dy = g.players[i].y - p.y, d = dx*dx+dy*dy; if (d < bd) { bd = d; o[0]=g.players[i].x; o[1]=g.players[i].y; }
  }
  if (g.mode == MODE_SPACE) for (auto& r : g.rocks) if (r.used) {
    float dx = r.x - p.x, dy = r.y - p.y, d = dx*dx+dy*dy; if (d < bd) { bd = d; o[0]=r.x; o[1]=r.y; }
  }
  o[2] = bd;
}
}
