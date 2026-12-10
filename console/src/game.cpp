#include "game.h"
#include "sfx.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace arena {

static const float TURN_SPEED    = 3.6f;    // рад/с
static const float ARENA_SPEED   = 70.f;    // px/с
static const float SPACE_THRUST  = 150.f;
static const float SPACE_MAXV    = 110.f;
static const float SPACE_DRAG    = 0.5f;
static const float BULLET_SPEED  = 170.f;
static const float FIRE_COOLDOWN = 0.32f;
static const float PLAYER_R      = 7.f;
static const float BODY_R        = 6.f;     // для стен чуть меньше
static const int16_t HIT_DAMAGE  = 25;
static const float RESPAWN_TIME  = 1.5f;
static const float SPAWN_INVULN  = 2.0f;
static const float OVER_TIME     = 4.0f;
static const float ROCK_R[4]     = {0, 5, 9, 14};

static const Rect ARENA_WALLS[] = {
  {0, 0, 240, 6}, {0, 234, 240, 6}, {0, 0, 6, 240}, {234, 0, 6, 240},  // рамка
  {106, 106, 28, 28},                                                  // центр
  {40, 60, 10, 60}, {190, 120, 10, 60},
};
static const float SPAWNS[4][3] = {  // x, y, угол
  {30, 30, 0.785f}, {210, 30, 2.356f}, {30, 210, -0.785f}, {210, 210, -2.356f},
};

// ---------- утилиты ----------
float Game::rnd() {
  rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
  return (rng & 0xFFFFFF) / 16777216.0f;
}
static float wrap(float v) {
  while (v < 0) v += WORLD;
  while (v >= WORLD) v -= WORLD;
  return v;
}

// Оставляет только корректный UTF-8 без " \ и управляющих символов; максимум maxCp символов.
static void sanitize(const char* in, char* out, size_t cap, int maxCp) {
  size_t o = 0; int cp = 0;
  const unsigned char* s = (const unsigned char*)(in ? in : "");
  while (*s && cp < maxCp) {
    int len = 0;
    if (*s < 0x80) len = 1;
    else if (*s >= 0xC2 && *s <= 0xDF) len = 2;
    else if (*s >= 0xE0 && *s <= 0xEF) len = 3;
    else if (*s >= 0xF0 && *s <= 0xF4) len = 4;
    else { s++; continue; }
    bool ok = true;
    for (int k = 1; k < len; k++) if ((s[k] & 0xC0) != 0x80) { ok = false; break; }
    if (!ok) { s++; continue; }
    if (len == 1 && (*s < 0x20 || *s == 0x7F || *s == '"' || *s == '\\')) { s++; continue; }
    if (o + len >= cap) break;
    for (int k = 0; k < len; k++) out[o++] = (char)s[k];
    s += len; cp++;
  }
  out[o] = 0;
}

void translit(const char* in, char* out, size_t cap) {
  static const char* LOW[] = {"a","b","v","g","d","e","zh","z","i","y","k","l","m","n","o","p",
                              "r","s","t","u","f","kh","ts","ch","sh","shch","","y","","e","yu","ya"};
  size_t o = 0;
  const unsigned char* s = (const unsigned char*)in;
  auto put = [&](const char* t) { while (*t && o + 1 < cap) out[o++] = *t++; };
  while (*s && o + 1 < cap) {
    if (*s < 0x80) { out[o++] = (char)*s++; continue; }
    if ((*s & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
      unsigned cp = ((*s & 0x1F) << 6) | (s[1] & 0x3F);
      s += 2;
      const char* t = nullptr; bool up = false; char tmp[8];
      if (cp >= 0x410 && cp <= 0x42F) { t = LOW[cp - 0x410]; up = true; }
      else if (cp >= 0x430 && cp <= 0x44F) t = LOW[cp - 0x430];
      else if (cp == 0x451 || cp == 0x401) { t = "yo"; up = cp == 0x401; }
      else if (cp == 0x456 || cp == 0x406) { t = "i";  up = cp == 0x406; }
      else if (cp == 0x457 || cp == 0x407) { t = "yi"; up = cp == 0x407; }
      else if (cp == 0x454 || cp == 0x404) { t = "ye"; up = cp == 0x404; }
      else if (cp == 0x491 || cp == 0x490) { t = "g";  up = cp == 0x490; }
      if (!t) { put("?"); continue; }
      strncpy(tmp, t, 7); tmp[7] = 0;
      if (up && tmp[0] >= 'a' && tmp[0] <= 'z') tmp[0] -= 32;
      put(tmp);
    } else {
      put("?");
      s++;
      while ((*s & 0xC0) == 0x80) s++;
    }
  }
  out[o] = 0;
}

// ---------- лобби ----------
void Game::init(uint32_t seed) {
  memset(this, 0, sizeof(*this));
  rng = seed ? seed : 0xC0FFEE;
  mode = MODE_ARENA; phase = PHASE_LOBBY; winner = -1;
}
int Game::find(const char* id) const {
  for (int i = 0; i < MAX_PLAYERS; i++)
    if (players[i].used && strncmp(players[i].id, id, ID_BYTES) == 0) return i;
  return -1;
}
int Game::addPlayer(const char* id) {
  int f = find(id);
  if (f >= 0) return f;
  for (int i = 0; i < MAX_PLAYERS; i++) if (!players[i].used) {
    memset(&players[i], 0, sizeof(Player));
    players[i].used = true;
    strncpy(players[i].id, id, ID_BYTES - 1);
    return i;
  }
  return -1;
}
int Game::joinedCount() const {
  int n = 0;
  for (int i = 0; i < MAX_PLAYERS; i++) if (players[i].used && players[i].joined) n++;
  return n;
}
void Game::setName(int s, const char* name) {
  if (s < 0 || s >= MAX_PLAYERS || !players[s].used) return;
  Player& p = players[s];
  sanitize(name, p.name, NAME_BYTES, 12);
  if (!p.name[0]) snprintf(p.name, NAME_BYTES, "Игрок%d", s + 1);
  p.joined = true;
  events |= EV_LOBBY;
}
void Game::setReady(int s, bool r) {
  if (s < 0 || s >= MAX_PLAYERS || !players[s].used || !players[s].joined) return;
  players[s].ready = r;
  events |= EV_LOBBY;
  tryStart();
}
void Game::setMode(Mode m) {
  if (phase != PHASE_LOBBY || m == mode) return;
  mode = m;
  for (auto& p : players) p.ready = false;   // чтобы игра не стартовала внезапно
  events |= EV_LOBBY;
}
void Game::setKeys(int s, uint8_t k) {
  if (s >= 0 && s < MAX_PLAYERS && players[s].used) players[s].keys = k & 15;
}
void Game::removePlayer(const char* id) {
  int s = find(id);
  if (s < 0) return;
  memset(&players[s], 0, sizeof(Player));
  events |= EV_LOBBY;
  if (phase == PHASE_PLAYING && aliveCount() < 2) endToLobby();
}
int Game::aliveCount() const {   // сколько участников в раунде
  int n = 0;
  for (auto& p : players) if (p.used && p.inGame) n++;
  return n;
}
void Game::tryStart() {
  if (phase != PHASE_LOBBY) return;
  int n = 0;
  for (auto& p : players) if (p.used && p.joined) { if (!p.ready) return; n++; }
  if (n >= 2) startGame();
}
void Game::endToLobby() {
  phase = PHASE_LOBBY;
  for (auto& p : players) { p.ready = false; p.inGame = false; p.keys = 0; }
  memset(bullets, 0, sizeof(bullets)); memset(rocks, 0, sizeof(rocks));
  events |= EV_END | EV_LOBBY;
}
uint8_t Game::takeEvents() { uint8_t e = events; events = 0; return e; }

// ---------- старт раунда ----------
bool Game::hitsWall(float x, float y, float r) const {
  for (int i = 0; i < wallCount; i++) {
    const Rect& w = walls[i];
    float cx = x < w.x ? w.x : (x > w.x + w.w ? w.x + w.w : x);
    float cy = y < w.y ? w.y : (y > w.y + w.h ? w.y + w.h : y);
    float dx = x - cx, dy = y - cy;
    if (dx * dx + dy * dy < r * r) return true;
  }
  return false;
}
void Game::spawnRock(uint8_t size, float x, float y, bool edge) {
  for (auto& r : rocks) if (!r.used) {
    r.used = true; r.size = size; r.id = ++rockSeq;
    if (edge) {
      if (rnd() < 0.5f) { x = rnd() < 0.5f ? 0 : WORLD - 1; y = rnd() * WORLD; }
      else              { y = rnd() < 0.5f ? 0 : WORLD - 1; x = rnd() * WORLD; }
    }
    r.x = x; r.y = y;
    float ang = rnd() * 6.2832f, sp = 15.f + rnd() * 25.f + (3 - size) * 10.f;
    r.vx = cosf(ang) * sp; r.vy = sinf(ang) * sp;
    return;
  }
}
void Game::placePlayer(int s, int idx) {
  Player& p = players[s];
  if (idx < 0) {  // респаун: самая дальняя от остальных точка
    float best = -1;
    idx = 0;
    for (int k = 0; k < 4; k++) {
      float m = 1e9f;
      for (int j = 0; j < MAX_PLAYERS; j++) {
        if (j == s || !players[j].used || !players[j].inGame || players[j].hp <= 0) continue;
        float dx = players[j].x - SPAWNS[k][0], dy = players[j].y - SPAWNS[k][1];
        float d = dx * dx + dy * dy; if (d < m) m = d;
      }
      if (m > best) { best = m; idx = k; }
    }
  }
  if (mode == MODE_SPACE) { p.x = 40 + rnd() * 160; p.y = 40 + rnd() * 160; p.a = rnd() * 6.28f; }
  else { p.x = SPAWNS[idx][0]; p.y = SPAWNS[idx][1]; p.a = SPAWNS[idx][2]; }
  p.vx = p.vy = 0; p.hp = 100; p.invuln = SPAWN_INVULN; p.respawn = 0; p.cooldown = 0.5f;
}
void Game::startGame() {
  phase = PHASE_PLAYING; winner = -1; overTimer = 0;
  memset(bullets, 0, sizeof(bullets)); memset(rocks, 0, sizeof(rocks));
  wallCount = 0;
  if (mode == MODE_ARENA) {
    wallCount = sizeof(ARENA_WALLS) / sizeof(Rect);
    memcpy(walls, ARENA_WALLS, sizeof(ARENA_WALLS));
  }
  int idx = 0;
  for (int i = 0; i < MAX_PLAYERS; i++) {
    Player& p = players[i];
    p.inGame = p.used && p.joined; p.keys = 0; p.score = 0; p.ready = false;
    if (p.inGame) { placePlayer(i, idx % 4); idx++; }
  }
  if (mode == MODE_SPACE) for (int i = 0; i < 5; i++) spawnRock(3, 0, 0, true);
  events |= EV_START | EV_LOBBY;
  sfx::emit(sfx::ROUND_START);
}

// ---------- шаг симуляции ----------
void Game::damage(int v, int16_t dmg) {
  Player& p = players[v];
  p.hp -= dmg;
  if (p.hp <= 0) { p.hp = 0; p.respawn = RESPAWN_TIME; p.keys = 0; sfx::emit(sfx::BOOM_BIG); }
  else sfx::emit(sfx::HIT);
}
void Game::stepPlayer(int i, float dt) {
  Player& p = players[i];
  if (p.hp <= 0) {
    p.respawn -= dt;
    if (p.respawn <= 0) placePlayer(i, -1);
    return;
  }
  if (p.invuln > 0) p.invuln -= dt;
  if (p.cooldown > 0) p.cooldown -= dt;
  float turn = ((p.keys & KEY_RIGHT) ? 1.f : 0.f) - ((p.keys & KEY_LEFT) ? 1.f : 0.f);
  p.a += turn * TURN_SPEED * dt;
  float c = cosf(p.a), s = sinf(p.a);
  if (mode == MODE_ARENA) {
    if (p.keys & KEY_UP) {
      float nx = p.x + c * ARENA_SPEED * dt, ny = p.y + s * ARENA_SPEED * dt;
      if (!hitsWall(nx, p.y, BODY_R)) p.x = nx;
      if (!hitsWall(p.x, ny, BODY_R)) p.y = ny;
    }
  } else {
    if (p.keys & KEY_UP) { p.vx += c * SPACE_THRUST * dt; p.vy += s * SPACE_THRUST * dt; }
    float k = 1.f - SPACE_DRAG * dt; p.vx *= k; p.vy *= k;
    float sp = sqrtf(p.vx * p.vx + p.vy * p.vy);
    if (sp > SPACE_MAXV) { p.vx *= SPACE_MAXV / sp; p.vy *= SPACE_MAXV / sp; }
    p.x = wrap(p.x + p.vx * dt); p.y = wrap(p.y + p.vy * dt);
  }
  if ((p.keys & KEY_FIRE) && p.cooldown <= 0) {
    for (auto& b : bullets) if (!b.used) {
      b.used = true; b.owner = i; b.life = mode == MODE_ARENA ? 1.6f : 1.2f;
      b.x = p.x + c * 9; b.y = p.y + s * 9;
      b.vx = c * BULLET_SPEED; b.vy = s * BULLET_SPEED;
      p.cooldown = FIRE_COOLDOWN;
      sfx::emit(sfx::SHOT);
      break;
    }
  }
}
void Game::stepBullets(float dt) {
  const int SUB = 2;
  for (auto& b : bullets) {
    if (!b.used) continue;
    b.life -= dt;
    if (b.life <= 0) { b.used = false; continue; }
    for (int sub = 0; sub < SUB && b.used; sub++) {
      b.x += b.vx * dt / SUB; b.y += b.vy * dt / SUB;
      if (mode == MODE_SPACE) { b.x = wrap(b.x); b.y = wrap(b.y); }
      else if (hitsWall(b.x, b.y, 1.5f)) { b.used = false; break; }
      for (int v = 0; v < MAX_PLAYERS && b.used; v++) {
        Player& q = players[v];
        if (!q.used || !q.inGame || q.hp <= 0 || v == b.owner || q.invuln > 0) continue;
        float dx = q.x - b.x, dy = q.y - b.y;
        if (dx * dx + dy * dy < (PLAYER_R + 1) * (PLAYER_R + 1)) {
          b.used = false;
          if (players[(int)b.owner].used) players[(int)b.owner].score += (mode == MODE_ARENA ? 1 : 5);
          damage(v, HIT_DAMAGE);
        }
      }
      if (mode == MODE_SPACE) for (auto& r : rocks) {
        if (!b.used) break;
        if (!r.used) continue;
        float dx = r.x - b.x, dy = r.y - b.y, rr = ROCK_R[r.size] + 1;
        if (dx * dx + dy * dy < rr * rr) {
          b.used = false;
          if (players[(int)b.owner].used) players[(int)b.owner].score += 4 - r.size;  // малые дороже: 1..3
          uint8_t sz = r.size; float rx = r.x, ry = r.y; r.used = false;
          sfx::emit(sfx::ROCK_BREAK);
          if (sz > 1) { spawnRock(sz - 1, rx, ry, false); spawnRock(sz - 1, rx, ry, false); }
        }
      }
    }
  }
}
void Game::stepRocks(float dt) {
  int n = 0;
  for (auto& r : rocks) if (r.used) { r.x = wrap(r.x + r.vx * dt); r.y = wrap(r.y + r.vy * dt); n++; }
  if (n < 4) spawnRock(3, 0, 0, true);
  for (int i = 0; i < MAX_PLAYERS; i++) {   // столкновение корабля с астероидом
    Player& p = players[i];
    if (!p.used || !p.inGame || p.hp <= 0 || p.invuln > 0) continue;
    for (auto& r : rocks) {
      if (!r.used) continue;
      float dx = p.x - r.x, dy = p.y - r.y, rr = ROCK_R[r.size] + 5;
      if (dx * dx + dy * dy < rr * rr) {
        damage(i, 20); p.invuln = 1.5f;
        float d = sqrtf(dx * dx + dy * dy) + 0.01f;
        p.vx = dx / d * 60; p.vy = dy / d * 60;
        break;
      }
    }
  }
}
void Game::checkWin() {
  for (int i = 0; i < MAX_PLAYERS; i++) {
    Player& p = players[i];
    if (p.used && p.inGame && p.score >= goal()) {
      phase = PHASE_OVER; winner = i; overTimer = OVER_TIME;
      strncpy(winnerName, p.name, NAME_BYTES - 1);
      for (auto& q : players) q.keys = 0;
      events |= EV_WINNER;
      sfx::emit(sfx::WIN);
      return;
    }
  }
}
void Game::step(float dt) {
  if (phase == PHASE_OVER) {
    overTimer -= dt;
    if (overTimer <= 0) endToLobby();
    return;
  }
  if (phase != PHASE_PLAYING) return;
  for (int i = 0; i < MAX_PLAYERS; i++) if (players[i].used && players[i].inGame) stepPlayer(i, dt);
  stepBullets(dt);
  if (mode == MODE_SPACE) stepRocks(dt);
  checkWin();
}

// ---------- JSON ----------
struct Out {
  char* b; size_t cap, n; bool ok;
  void f(const char* fmt, ...) {
    if (!ok) return;
    va_list ap; va_start(ap, fmt);
    int w = vsnprintf(b + n, cap - n, fmt, ap);
    va_end(ap);
    if (w < 0 || (size_t)w >= cap - n) ok = false; else n += w;
  }
};
static const char* modeName(Mode m) { return m == MODE_ARENA ? "arena" : "space"; }

size_t Game::writeLobby(char* buf, size_t cap) const {
  Out o{buf, cap, 0, true};
  o.f("{\"t\":\"lobby\",\"game\":\"%s\",\"players\":[", modeName(mode));
  bool first = true;
  for (auto& p : players) if (p.used && p.joined) {
    o.f("%s{\"id\":\"%s\",\"name\":\"%s\",\"ready\":%s}", first ? "" : ",", p.id, p.name, p.ready ? "true" : "false");
    first = false;
  }
  o.f("]}");
  return o.ok ? o.n : 0;
}
size_t Game::writeStart(char* buf, size_t cap) const {
  Out o{buf, cap, 0, true};
  o.f("{\"t\":\"start\",\"game\":\"%s\",\"goal\":%d,\"walls\":[", modeName(mode), goal());
  for (int i = 0; i < wallCount; i++)
    o.f("%s[%d,%d,%d,%d]", i ? "," : "", walls[i].x, walls[i].y, walls[i].w, walls[i].h);
  o.f("]}");
  return o.ok ? o.n : 0;
}
size_t Game::writeState(char* buf, size_t cap) const {
  Out o{buf, cap, 0, true};
  o.f("{\"t\":\"state\",\"players\":[");
  bool first = true;
  for (auto& p : players) if (p.used && p.inGame) {
    o.f("%s{\"id\":\"%s\",\"n\":\"%s\",\"k\":%d,\"x\":%.1f,\"y\":%.1f,\"a\":%.2f,\"hp\":%d,\"i\":%d}",
        first ? "" : ",", p.id, p.name, p.score, p.x, p.y, p.a, p.hp, p.invuln > 0 ? 1 : 0);
    first = false;
  }
  o.f("],\"bullets\":[");
  first = true;
  for (auto& b : bullets) if (b.used) { o.f("%s{\"x\":%.1f,\"y\":%.1f}", first ? "" : ",", b.x, b.y); first = false; }
  o.f("]");
  if (mode == MODE_SPACE) {
    o.f(",\"rocks\":[");
    first = true;
    for (auto& r : rocks) if (r.used) {
      o.f("%s{\"id\":%u,\"x\":%.1f,\"y\":%.1f,\"r\":%d}", first ? "" : ",", r.id, r.x, r.y, (int)ROCK_R[r.size]);
      first = false;
    }
    o.f("]");
  }
  o.f("}");
  return o.ok ? o.n : 0;
}
size_t Game::writeWinner(char* buf, size_t cap) const {
  Out o{buf, cap, 0, true};
  o.f("{\"t\":\"winner\",\"name\":\"%s\"}", winnerName);
  return o.ok ? o.n : 0;
}

}  // namespace arena
