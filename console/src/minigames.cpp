// Pong, Tanks, Doom-like. См. minigames.h. Только C++11 (Arduino-ESP32 2.x собирает с gnu++11).
#include "minigames.h"
#include "sfx.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

namespace mini {
namespace {

const float PI_F = 3.14159265f;

inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline float absf(float v) { return v < 0 ? -v : v; }
inline float wrapPi(float a) {
  while (a > PI_F) a -= 2 * PI_F;
  while (a < -PI_F) a += 2 * PI_F;
  return a;
}
inline int iround(float v) { return (int)(v + (v >= 0 ? 0.5f : -0.5f)); }
inline float dist2(float ax, float ay, float bx, float by) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by); }

struct Rng {
  uint32_t s;
  Rng() : s(0x9E3779B9u) {}
  void seed(uint32_t v) { s = v ? v : 0x9E3779B9u; for (int i = 0; i < 4; i++) next(); }
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  float f() { return (next() >> 8) * (1.0f / 16777216.0f); }
  float range(float a, float b) { return a + (b - a) * f(); }
  int below(int n) { return (int)(next() % (uint32_t)n); }
};

inline uint16_t shade(int r, int g, int b, float k) {
  r = (int)(r * k); g = (int)(g * k); b = (int)(b * k);
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  return rgb((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

const uint16_t C_TEXT = rgb(230, 237, 247);
const uint16_t C_DIM  = rgb(132, 147, 173);
const uint16_t C_ME   = rgb(91, 227, 164);
const uint16_t C_FOE  = rgb(255, 107, 107);
const uint16_t C_GOLD = rgb(255, 209, 102);

// Рамка с итогом партии
void banner(Gfx& g, uint16_t bg, uint16_t border, const char* title, uint16_t titleCol, const char* l1, const char* l2) {
  g.fillRect(30, 78, 180, 84, bg);
  g.fillRect(30, 78, 180, 2, border); g.fillRect(30, 160, 180, 2, border);
  g.fillRect(30, 78, 2, 84, border);  g.fillRect(208, 78, 2, 84, border);
  g.text(title, 120, 88, titleCol, bg, 4, ALIGN_CENTER);
  if (l1) g.text(l1, 120, 124, C_TEXT, bg, 2, ALIGN_CENTER);
  if (l2) g.text(l2, 120, 142, C_DIM, bg, 2, ALIGN_CENTER);
}

// ============================================================================= PONG
const float PADH = 44, PADW = 6, BALL = 6, PMARGIN = 10;
const int WIN_SCORE = 7;

class Pong : public Solo {
 public:
  Pong() : py(H / 2), ay(H / 2), bx(H / 2), by(H / 2), bvx(0), bvy(0), speed(140), serveT(0), aiErr(0), hitFlash(0), ps(0), as(0), state(ST_SERVE) {}
  const char* name() const override { return "PONG"; }
  bool over() const override { return state == ST_OVER; }

  void reset(uint32_t seed) override {
    rng.seed(seed);
    ps = as = 0; py = ay = H / 2; hitFlash = 0; aiErr = 0;
    serve(rng.below(2) ? 1 : -1);
  }

  void step(float dt, const Pad& p) override {
    if (state == ST_OVER) return;
    float v = absf(p.ly) > absf(p.ry) ? p.ly : p.ry;                 // любой стик, вверх = ракетка вверх
    py = clampf(py - v * 240.f * dt, PADH / 2, H - PADH / 2);

    float target = (state == ST_PLAY && bvx > 0) ? by + aiErr : H / 2.f;   // соперник следит, пока мяч летит к нему
    float aiSpeed = 120.f + 8.f * ps;                                       // чем больше очков у игрока, тем быстрее соперник
    float d = target - ay, mv = aiSpeed * dt;
    if (absf(d) > 3) ay += clampf(d, -mv, mv);
    ay = clampf(ay, PADH / 2, H - PADH / 2);

    hitFlash = hitFlash > dt ? hitFlash - dt : 0;
    if (state == ST_SERVE) { serveT -= dt; if (serveT <= 0) state = ST_PLAY; return; }
    int n = (int)(speed * dt / 2.f) + 1;                                    // под-шаги, чтобы мяч не проскакивал ракетку
    float h = dt / n;
    for (int i = 0; i < n && state == ST_PLAY; i++) moveBall(h);
  }

  void draw(Gfx& g) override {
    const uint16_t bg = rgb(8, 10, 24);
    g.fillRect(0, 0, W, H, bg);
    for (int y = 0; y < H; y += 16) g.fillRect(W / 2 - 1, y + 4, 2, 8, rgb(55, 66, 96));
    g.fillRect(0, 0, W, 2, rgb(55, 66, 96)); g.fillRect(0, H - 2, W, 2, rgb(55, 66, 96));
    char b[8];
    snprintf(b, sizeof b, "%d", ps); g.text(b, 84, 12, C_ME, bg, 4, ALIGN_CENTER);
    snprintf(b, sizeof b, "%d", as); g.text(b, 156, 12, C_FOE, bg, 4, ALIGN_CENTER);
    g.fillRect((int)PMARGIN, iround(py - PADH / 2), (int)PADW, (int)PADH, C_ME);
    g.fillRect((int)(W - PMARGIN - PADW), iround(ay - PADH / 2), (int)PADW, (int)PADH, C_FOE);
    g.fillRect(iround(bx - BALL / 2), iround(by - BALL / 2), (int)BALL, (int)BALL, hitFlash > 0 ? C_GOLD : C_TEXT);
    if (ps + as == 0 && state == ST_SERVE) g.text("Stick up/down = paddle", 120, 206, C_DIM, bg, 2, ALIGN_CENTER);
    if (state == ST_OVER) {
      char s[24]; snprintf(s, sizeof s, "%d : %d", ps, as);
      bool win = ps > as;
      banner(g, rgb(26, 33, 48), win ? C_ME : C_FOE, win ? "YOU WIN!" : "YOU LOSE", win ? C_ME : C_FOE, s, nullptr);
    }
  }

 private:
  enum { ST_SERVE, ST_PLAY, ST_OVER };
  float py, ay, bx, by, bvx, bvy, speed, serveT, aiErr, hitFlash;
  int ps, as, state;
  Rng rng;

  void serve(int dir) {
    bx = W / 2.f; by = rng.range(80.f, 160.f);
    speed = 140.f;
    float a = rng.range(-0.5f, 0.5f);
    bvx = dir * speed * cosf(a); bvy = speed * sinf(a);
    serveT = 1.0f; state = ST_SERVE;
  }
  void bounce(float padY, int dirx, float newX) {
    float off = clampf((by - padY) / (PADH / 2 + BALL / 2), -1.f, 1.f);
    speed = speed * 1.06f + 3.f; if (speed > 330.f) speed = 330.f;
    float a = off * 0.9f;
    bvx = dirx * speed * cosf(a); bvy = speed * sinf(a);
    bx = newX; hitFlash = 0.08f;
    sfx::emit(sfx::PONG_PADDLE);
  }
  void moveBall(float h) {
    bx += bvx * h; by += bvy * h;
    if (by < BALL / 2) { by = BALL / 2; bvy = absf(bvy); sfx::emit(sfx::PONG_WALL); }
    if (by > H - BALL / 2) { by = H - BALL / 2; bvy = -absf(bvy); sfx::emit(sfx::PONG_WALL); }
    const float lx = PMARGIN + PADW, rx = W - PMARGIN - PADW;
    if (bvx < 0 && bx - BALL / 2 <= lx && bx + BALL / 2 >= PMARGIN && absf(by - py) <= PADH / 2 + BALL / 2) {
      bounce(py, +1, lx + BALL / 2 + 0.1f);
    } else if (bvx > 0 && bx + BALL / 2 >= rx && bx - BALL / 2 <= W - PMARGIN && absf(by - ay) <= PADH / 2 + BALL / 2) {
      bounce(ay, -1, rx - BALL / 2 - 0.1f);
      aiErr = rng.range(-16.f, 16.f);
    }
    if (bx < -BALL)     { as++; scored(-1); }
    else if (bx > W + BALL) { ps++; scored(+1); }
  }
  void scored(int ballWentDir) {
    if (ps >= WIN_SCORE || as >= WIN_SCORE) { state = ST_OVER; sfx::emit(ps > as ? sfx::WIN : sfx::LOSE); return; }
    sfx::emit(ballWentDir > 0 ? sfx::POINT_UP : sfx::POINT_DOWN);
    serve(ballWentDir);                      // следующая подача — в сторону того, кто пропустил
  }
};

// ============================================================================= TANKS
const int TN = 15, TS = 16;
const char* const TMAP[TN] = {
  "###############",
  "#.............#",
  "#.##.......##.#",
  "#.#....#....#.#",
  "#.....###.....#",
  "#.............#",
  "#...#.....#...#",
  "#.....###.....#",
  "#...#.....#...#",
  "#.............#",
  "#.....###.....#",
  "#.#....#....#.#",
  "#.##.......##.#",
  "#.............#",
  "###############",
};

struct Tank {
  bool used;
  int hp;
  float x, y, a, t;       // позиция, угол корпуса, угол башни
  float cool, inv, wander, wd, stuck, sgn, flash;
};
struct Bullet { bool used, mine; int bounce; float x, y, vx, vy, life; };
struct Boom { float x, y, t, big; };

// Прямоугольник, повёрнутый на угол (c = cos, s = sin), двумя треугольниками
void rotRect(Gfx& g, float cx, float cy, float c, float s, float u0, float v0, float u1, float v1, uint16_t col) {
  int x[4], y[4];
  const float us[4] = {u0, u1, u1, u0}, vs[4] = {v0, v0, v1, v1};
  for (int i = 0; i < 4; i++) { x[i] = iround(cx + us[i] * c - vs[i] * s); y[i] = iround(cy + us[i] * s + vs[i] * c); }
  g.fillTri(x[0], y[0], x[1], y[1], x[2], y[2], col);
  g.fillTri(x[0], y[0], x[2], y[2], x[3], y[3], col);
}

class Tanks : public Solo {
 public:
  Tanks() : wave(0), score(0), banner_(0), dead(false) { memset(&pl, 0, sizeof pl); memset(en, 0, sizeof en); memset(bl, 0, sizeof bl); memset(booms, 0, sizeof booms); memset(dist, 0, sizeof dist); }
  const char* name() const override { return "TANKS"; }
  bool over() const override { return dead; }

  void reset(uint32_t seed) override {
    rng.seed(seed);
    wave = 0; score = 0; dead = false; banner_ = 0;
    memset(&pl, 0, sizeof pl); memset(en, 0, sizeof en); memset(bl, 0, sizeof bl); memset(booms, 0, sizeof booms);
    pl.used = true; pl.hp = 5; pl.x = 1.5f * TS; pl.y = 13.5f * TS; pl.a = pl.t = -PI_F / 2;
    nextWave();
  }

  void step(float dt, const Pad& p) override {
    for (Boom& b : booms) if (b.t > 0) b.t -= dt;
    if (dead) return;
    if (pl.inv > 0) pl.inv -= dt;
    stepPlayer(dt, p);
    computePaths();
    if (banner_ > 0) banner_ -= dt;
    else for (Tank& e : en) if (e.used) stepEnemy(e, dt);
    stepBullets(dt);
    if (!dead && banner_ <= 0 && aliveEnemies() == 0) nextWave();
  }

  void draw(Gfx& g) override {
    const uint16_t ground = rgb(30, 40, 34), wall = rgb(78, 98, 80), wallHi = rgb(104, 128, 104), wallLo = rgb(52, 68, 56);
    g.fillRect(0, 0, W, H, ground);
    for (int y = 0; y < TN; y++) for (int x = 0; x < TN; x++) if (TMAP[y][x] == '#') {
      g.fillRect(x * TS, y * TS, TS, TS, wall);
      g.fillRect(x * TS, y * TS, TS, 1, wallHi); g.fillRect(x * TS, y * TS, 1, TS, wallHi);
      g.fillRect(x * TS, y * TS + TS - 1, TS, 1, wallLo); g.fillRect(x * TS + TS - 1, y * TS, 1, TS, wallLo);
    }
    for (const Boom& b : booms) if (b.t > 0) {
      float k = 1.f - b.t / (b.big > 0 ? 0.6f : 0.35f);
      int r = (int)((b.big > 0 ? 8 : 4) + k * (b.big > 0 ? 26 : 12));
      g.fillCircle(iround(b.x), iround(b.y), r, k < 0.5f ? rgb(255, 150, 40) : rgb(200, 70, 30));
      g.fillCircle(iround(b.x), iround(b.y), r / 2, k < 0.5f ? rgb(255, 235, 140) : rgb(255, 150, 40));
    }
    for (const Tank& e : en) if (e.used) {
      uint16_t hull = e.hp >= 3 ? rgb(170, 80, 200) : (e.hp == 2 ? rgb(240, 140, 60) : C_FOE);
      drawTank(g, e, e.flash > 0 ? C_TEXT : hull);
    }
    if (pl.hp > 0 && !(pl.inv > 0 && ((int)(pl.inv * 12) & 1))) drawTank(g, pl, C_ME);
    for (const Bullet& b : bl) if (b.used) g.fillRect(iround(b.x) - 1, iround(b.y) - 1, 3, 3, b.mine ? C_GOLD : rgb(255, 120, 80));

    for (int i = 0; i < 5; i++) g.fillRect(4 + i * 9, 4, 7, 7, i < pl.hp ? C_ME : rgb(40, 56, 48));
    char s[32]; snprintf(s, sizeof s, "W%d  %d", wave, score);
    g.text(s, 236, 2, C_TEXT, wall, 2, ALIGN_RIGHT);
    if (banner_ > 0 && !dead) {
      char w[16]; snprintf(w, sizeof w, "WAVE %d", wave);
      g.fillRect(56, 100, 128, 34, rgb(10, 13, 19));
      g.text(w, 120, 104, C_GOLD, rgb(10, 13, 19), 4, ALIGN_CENTER);
    }
    if (dead) {
      char a[24], b[24]; snprintf(a, sizeof a, "Score %d", score); snprintf(b, sizeof b, "Wave %d", wave);
      banner(g, rgb(26, 33, 48), C_FOE, "GAME OVER", C_FOE, a, b);
    }
  }

 private:
  Tank pl, en[6];
  Bullet bl[32];
  Boom booms[10];
  int wave, score;
  float banner_;
  bool dead;
  int8_t dist[TN][TN];     // расстояние в клетках до игрока (для обхода стен)
  Rng rng;

  static bool solid(float x, float y) {
    int tx = (int)floorf(x / TS), ty = (int)floorf(y / TS);
    if (tx < 0 || ty < 0 || tx >= TN || ty >= TN) return true;
    return TMAP[ty][tx] == '#';
  }
  static bool sight(float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay, d = sqrtf(dx * dx + dy * dy);
    int n = (int)(d / 4) + 1;
    for (int i = 1; i < n; i++) if (solid(ax + dx * i / n, ay + dy * i / n)) return false;
    return true;
  }
  int aliveEnemies() const { int n = 0; for (const Tank& e : en) if (e.used) n++; return n; }

  bool blocked(const Tank& self, float x, float y) const {
    const float R = 6.5f;
    if (solid(x - R, y - R) || solid(x + R, y - R) || solid(x - R, y + R) || solid(x + R, y + R)) return true;
    if (&self != &pl && pl.hp > 0 && dist2(x, y, pl.x, pl.y) < 13 * 13) return true;
    for (const Tank& o : en) if (o.used && &o != &self && dist2(x, y, o.x, o.y) < 13 * 13) return true;
    return false;
  }
  bool moveTank(Tank& t, float dx, float dy) {                 // true, если упёрлись
    bool blk = false;
    if (dx != 0) { if (!blocked(t, t.x + dx, t.y)) t.x += dx; else blk = true; }
    if (dy != 0) { if (!blocked(t, t.x, t.y + dy)) t.y += dy; else blk = true; }
    return blk;
  }

  void computePaths() {
    for (int y = 0; y < TN; y++) for (int x = 0; x < TN; x++) dist[y][x] = 99;
    int sx = (int)(pl.x / TS), sy = (int)(pl.y / TS);
    if (sx < 0 || sy < 0 || sx >= TN || sy >= TN || TMAP[sy][sx] == '#') return;
    int qx[TN * TN], qy[TN * TN], head = 0, tail = 0;
    dist[sy][sx] = 0; qx[tail] = sx; qy[tail++] = sy;
    static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
    while (head < tail) {
      int x = qx[head], y = qy[head++];
      for (int k = 0; k < 4; k++) {
        int nx = x + DX[k], ny = y + DY[k];
        if (nx < 0 || ny < 0 || nx >= TN || ny >= TN || TMAP[ny][nx] == '#' || dist[ny][nx] != 99) continue;
        dist[ny][nx] = (int8_t)(dist[y][x] + 1); qx[tail] = nx; qy[tail++] = ny;
      }
    }
  }

  void addBoom(float x, float y, bool big) {
    for (Boom& b : booms) if (b.t <= 0) { b.x = x; b.y = y; b.big = big ? 1.f : 0.f; b.t = big ? 0.6f : 0.35f; return; }
  }
  void fire(const Tank& t, bool mine) {
    for (Bullet& b : bl) if (!b.used) {
      sfx::emit(mine ? sfx::SHOT : sfx::SHOT_ENEMY);
      float sp = mine ? 210.f : 135.f;
      b.used = true; b.mine = mine; b.bounce = 1; b.life = 1.8f;
      b.x = t.x + cosf(t.t) * 11; b.y = t.y + sinf(t.t) * 11;
      b.vx = cosf(t.t) * sp; b.vy = sinf(t.t) * sp;
      return;
    }
  }
  void hitEnemy(Tank& e) {
    if (--e.hp <= 0) { e.used = false; score += 100; addBoom(e.x, e.y, false); sfx::emit(sfx::BOOM); }
    else { e.flash = 0.1f; sfx::emit(sfx::HIT); }
  }
  void hurtPlayer() {
    pl.hp--; pl.inv = 1.0f;
    if (pl.hp <= 0) { pl.hp = 0; dead = true; addBoom(pl.x, pl.y, true); sfx::emit(sfx::BOOM_BIG); sfx::emit(sfx::LOSE); }
    else { addBoom(pl.x, pl.y, false); sfx::emit(sfx::HURT); }
  }

  void stepPlayer(float dt, const Pad& p) {
    float mx = p.lx, my = -p.ly;                                // экран: y вниз
    float mag = sqrtf(mx * mx + my * my);
    if (mag > 0.01f) {
      if (mag > 1.f) { mx /= mag; my /= mag; }
      moveTank(pl, mx * 64.f * dt, my * 64.f * dt);
      pl.a += clampf(wrapPi(atan2f(my, mx) - pl.a), -8 * dt, 8 * dt);
    }
    float rmag = sqrtf(p.rx * p.rx + p.ry * p.ry);
    bool aimed = false;
    if (rmag > 0.05f) {
      float want = atan2f(-p.ry, p.rx), diff = wrapPi(want - pl.t);
      pl.t += clampf(diff, -10 * dt, 10 * dt);
      aimed = absf(wrapPi(want - pl.t)) < 0.25f;
    }
    pl.cool -= dt;
    if (((rmag > 0.5f && aimed) || p.a || p.b) && pl.cool <= 0) { fire(pl, true); pl.cool = 0.38f; }
  }

  void stepEnemy(Tank& e, float dt) {
    if (e.flash > 0) e.flash -= dt;
    float dx = pl.x - e.x, dy = pl.y - e.y, d = sqrtf(dx * dx + dy * dy) + 0.001f;
    bool los = pl.hp > 0 && sight(e.x, e.y, pl.x, pl.y);
    int wv = wave > 10 ? 10 : wave;
    float want = atan2f(dy, dx);
    e.t += clampf(wrapPi(want - e.t), -(2.0f + 0.12f * wv) * dt, (2.0f + 0.12f * wv) * dt);

    float spd = 34.f + 3.f * wv, mx = 0, my = 0;
    if (e.wander > 0) { e.wander -= dt; mx = cosf(e.wd); my = sinf(e.wd); }
    else if (los && d < 90) { mx = -dy / d * e.sgn; my = dx / d * e.sgn; spd *= 0.6f; }   // держим дистанцию, кружим
    else if (los) { mx = dx / d; my = dy / d; }
    else {                                                                              // идём по клеткам к игроку
      int tx = (int)(e.x / TS), ty = (int)(e.y / TS);
      if (tx >= 0 && ty >= 0 && tx < TN && ty < TN) {
        static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
        int best = dist[ty][tx], bx = -1, by = -1;
        for (int k = 0; k < 4; k++) {
          int nx = tx + DX[k], ny = ty + DY[k];
          if (nx < 0 || ny < 0 || nx >= TN || ny >= TN) continue;
          if (dist[ny][nx] < best) { best = dist[ny][nx]; bx = nx; by = ny; }
        }
        if (bx >= 0) {
          float cx = (bx + 0.5f) * TS - e.x, cy = (by + 0.5f) * TS - e.y, cl = sqrtf(cx * cx + cy * cy) + 0.001f;
          mx = cx / cl; my = cy / cl;
        } else { mx = dx / d; my = dy / d; }
      }
    }
    bool blk = moveTank(e, mx * spd * dt, my * spd * dt);
    if (blk && (mx != 0 || my != 0)) {
      e.stuck += dt;
      if (e.stuck > 0.6f) { e.stuck = 0; e.wander = 0.7f; e.wd = rng.range(0, 2 * PI_F); e.sgn = -e.sgn; }
    } else e.stuck = 0;
    if (mx != 0 || my != 0) e.a += clampf(wrapPi(atan2f(my, mx) - e.a), -6 * dt, 6 * dt);

    e.cool -= dt;
    if (los && e.cool <= 0 && d < 180 && absf(wrapPi(want - e.t)) < 0.12f) {
      fire(e, false);
      e.cool = rng.range(1.5f, 2.6f) - 0.07f * wv;
    }
  }

  void stepBullets(float dt) {
    for (Bullet& b : bl) {
      if (!b.used) continue;
      b.life -= dt;
      if (b.life <= 0) { b.used = false; continue; }
      float nx = b.x + b.vx * dt, ny = b.y + b.vy * dt;
      if (solid(nx, b.y)) { b.vx = -b.vx; b.bounce--; } else b.x = nx;
      if (solid(b.x, ny)) { b.vy = -b.vy; b.bounce--; } else b.y = ny;
      if (b.bounce < 0) { b.used = false; continue; }
      if (b.mine) {
        for (Tank& e : en) if (e.used && dist2(b.x, b.y, e.x, e.y) < 8 * 8) { b.used = false; hitEnemy(e); break; }
      } else if (pl.hp > 0 && pl.inv <= 0 && dist2(b.x, b.y, pl.x, pl.y) < 7 * 7) {
        b.used = false; hurtPlayer();
      }
    }
  }

  void nextWave() {
    wave++; banner_ = 1.6f;
    if (wave > 1) sfx::emit(sfx::WAVE); else sfx::emit(sfx::ROUND_START);
    if (pl.hp < 5) pl.hp++;
    int n = wave + 1; if (n > 6) n = 6;
    memset(en, 0, sizeof en);
    for (int i = 0; i < n; i++) {
      Tank& e = en[i];
      float x = 13.5f * TS, y = 1.5f * TS;
      for (int tries = 0; tries < 80; tries++) {
        int tx = 1 + rng.below(13), ty = 1 + rng.below(13);
        if (TMAP[ty][tx] == '#') continue;
        float cx = (tx + 0.5f) * TS, cy = (ty + 0.5f) * TS;
        if (dist2(cx, cy, pl.x, pl.y) < 100 * 100) continue;
        bool ok = true;
        for (int j = 0; j < i; j++) if (dist2(cx, cy, en[j].x, en[j].y) < 32 * 32) ok = false;
        if (!ok) continue;
        x = cx; y = cy; break;
      }
      e.used = true; e.x = x; e.y = y; e.a = e.t = PI_F / 2;
      e.hp = 1 + ((wave >= 3 && i % 2 == 0) ? 1 : 0) + ((wave >= 6 && i == 0) ? 1 : 0);
      e.cool = rng.range(1.2f, 2.4f); e.sgn = (i & 1) ? 1.f : -1.f;
    }
  }

  void drawTank(Gfx& g, const Tank& t, uint16_t hull) {
    float c = cosf(t.a), s = sinf(t.a);
    const uint16_t track = rgb(20, 24, 24);
    rotRect(g, t.x, t.y, c, s, -8, -7, 8, -4, track);
    rotRect(g, t.x, t.y, c, s, -8, 4, 8, 7, track);
    rotRect(g, t.x, t.y, c, s, -7, -4.5f, 7, 4.5f, hull);
    float tc = cosf(t.t), ts = sinf(t.t);
    rotRect(g, t.x, t.y, tc, ts, 0, -1.5f, 13, 1.5f, rgb(30, 36, 36));
    g.fillCircle(iround(t.x), iround(t.y), 4, rgb(30, 36, 36));
    g.fillCircle(iround(t.x), iround(t.y), 3, hull);
  }
};

// ============================================================================= DOOM-LIKE
const int MW = 16, MH = 16;
const int COLS = 120, COLW = 2, VH = 208;      // 120 столбцов по 2 px = 240 px; ниже — панель
const char* const DMAP[MH] = {
  "################",
  "#P.....#.......#",
  "#.####.#.#####.#",
  "#.#....#.....#.#",
  "#.#.########.#.#",
  "#.#..........#.#",
  "#.##########.#.#",
  "#............#.#",
  "####.#######.#.#",
  "#....#.....#...#",
  "#.####.###.###.#",
  "#......#.......#",
  "#.######.#####.#",
  "#.#....#.....#.#",
  "#...##...###...#",
  "################",
};
const int SPAWNS[][2] = {{13, 1}, {9, 1}, {12, 3}, {10, 5}, {5, 5}, {7, 7}, {11, 7}, {4, 9}, {8, 9}, {13, 9}, {3, 11}, {10, 11}, {14, 13}, {5, 13}, {9, 13}, {2, 14}};
const int NSPAWNS = (int)(sizeof(SPAWNS) / sizeof(SPAWNS[0]));
const int PICKS[][3] = {{5, 3, 0}, {9, 7, 0}, {6, 9, 0}, {11, 13, 0}, {4, 1, 1}, {12, 5, 1}, {9, 11, 1}, {1, 13, 1}};   // x, y, тип (0 аптечка, 1 патроны)
const int NPICKS = (int)(sizeof(PICKS) / sizeof(PICKS[0]));
const int NE = 8, NB = 12;

struct Seg { float v0, v1; uint8_t r, g, b; };
struct Hit { float dist; int side, mx, my; float u; };
enum { K_IMP, K_CORPSE, K_BALL, K_MED, K_AMMO };
struct Sprite { float depth, tx; int kind; bool atk, pain; float hf, wf, zoff; };

struct Enemy { int state, hp; float x, y, cool, melee, pain, atk; };   // state: 0 спит, 1 охотится, 2 убит
struct Ball  { bool used; float x, y, vx, vy, life; };
struct Pick  { bool used; int type; float x, y; };

class Doom : public Solo {
 public:
  Doom() : px(1.5f), py(1.5f), ang(0), hp(100), ammo(40), kills(0), cool(0), flash(0), recoil(0), hurt(0), playT(0), won(false), dead(false) {
    memset(en, 0, sizeof en); memset(balls, 0, sizeof balls); memset(pk, 0, sizeof pk); memset(zbuf, 0, sizeof zbuf); memset(dist, 0, sizeof dist);
  }
  const char* name() const override { return "DOOM"; }
  bool over() const override { return won || dead; }

  void reset(uint32_t seed) override {
    rng.seed(seed);
    px = 1.5f; py = 1.5f; ang = 0; hp = 100; ammo = 40; kills = 0;
    cool = flash = recoil = hurt = playT = 0; won = dead = false;
    memset(en, 0, sizeof en); memset(balls, 0, sizeof balls); memset(pk, 0, sizeof pk);
    int order[16]; for (int i = 0; i < NSPAWNS; i++) order[i] = i;
    for (int i = NSPAWNS - 1; i > 0; i--) { int j = rng.below(i + 1), t = order[i]; order[i] = order[j]; order[j] = t; }
    for (int i = 0; i < NE; i++) {
      en[i].x = SPAWNS[order[i]][0] + 0.5f; en[i].y = SPAWNS[order[i]][1] + 0.5f; en[i].hp = 30;
      en[i].cool = rng.range(0.8f, 2.0f);
    }
    for (int i = 0; i < NPICKS; i++) { pk[i].used = true; pk[i].x = PICKS[i][0] + 0.5f; pk[i].y = PICKS[i][1] + 0.5f; pk[i].type = PICKS[i][2]; }
  }

  void step(float dt, const Pad& p) override {
    if (flash > 0) flash -= dt;
    if (recoil > 0) recoil -= dt;
    if (hurt > 0) hurt -= dt;
    if (over()) return;
    playT += dt;
    cool -= dt;

    ang += p.lx * 2.6f * dt;
    float dx = cosf(ang), dy = sinf(ang), fwd = p.ly * 2.7f * dt, str = p.rx * 2.2f * dt;
    movePlayer(dx * fwd - dy * str, dy * fwd + dx * str);

    if ((p.a || p.b) && cool <= 0 && ammo > 0) shoot();

    computePaths();
    for (int i = 0; i < NE; i++) if (en[i].state != 2) stepEnemy(i, dt);
    for (Ball& b : balls) if (b.used) {
      b.life -= dt;
      b.x += b.vx * dt; b.y += b.vy * dt;
      if (b.life <= 0 || isWall((int)b.x, (int)b.y)) { b.used = false; continue; }
      if (dist2(b.x, b.y, px, py) < 0.35f * 0.35f) { b.used = false; hurtPlayer(8); }
    }
    for (Pick& k : pk) if (k.used && dist2(k.x, k.y, px, py) < 0.55f * 0.55f) {
      if (k.type == 0) { if (hp < 100) { hp += 25; if (hp > 100) hp = 100; k.used = false; sfx::emit(sfx::PICKUP); } }
      else { if (ammo < 99) { ammo += 12; if (ammo > 99) ammo = 99; k.used = false; sfx::emit(sfx::PICKUP); } }
    }
    if (kills >= NE && !won) { won = true; sfx::emit(sfx::WIN); }
  }

  void draw(Gfx& g) override {
    drawView(g);
    drawSprites(g);
    drawWeapon(g);
    if (hurt > 0 && !dead) {                                  // красная рамка при попадании
      const uint16_t c = rgb(190, 20, 20);
      g.fillRect(0, 0, W, 6, c); g.fillRect(0, VH - 6, W, 6, c); g.fillRect(0, 0, 6, VH, c); g.fillRect(W - 6, 0, 6, VH, c);
    }
    drawMinimap(g);
    drawHud(g);
    if (dead) {
      char a[32]; snprintf(a, sizeof a, "Kills %d / %d", kills, NE);
      banner(g, rgb(40, 8, 8), C_FOE, "YOU DIED", C_FOE, a, nullptr);
    } else if (won) {
      char a[32], b[32]; snprintf(a, sizeof a, "Time %d:%02d", (int)playT / 60, (int)playT % 60); snprintf(b, sizeof b, "Health %d", hp);
      banner(g, rgb(8, 36, 20), C_ME, "LEVEL CLEAR", C_ME, a, b);
    }
  }

 private:
  float px, py, ang;
  int hp, ammo, kills;
  float cool, flash, recoil, hurt, playT;
  bool won, dead;
  Enemy en[NE];
  Ball balls[NB];
  Pick pk[NPICKS];
  float zbuf[COLS];
  int8_t dist[MH][MW];
  Rng rng;

  static bool isWall(int x, int y) { return x < 0 || y < 0 || x >= MW || y >= MH || DMAP[y][x] == '#'; }
  static bool freeAt(float x, float y, float r) {
    return !isWall((int)(x - r), (int)(y - r)) && !isWall((int)(x + r), (int)(y - r)) && !isWall((int)(x - r), (int)(y + r)) && !isWall((int)(x + r), (int)(y + r));
  }
  static void tryMove(float& x, float& y, float dx, float dy, float r) {
    if (freeAt(x + dx, y, r)) x += dx;
    if (freeAt(x, y + dy, r)) y += dy;
  }
  // Игрок не проходит сквозь монстров (но может отойти, если уже стоит вплотную)
  bool monsterBlocks(float nx, float ny) const {
    for (int i = 0; i < NE; i++) {
      if (en[i].state == 2) continue;
      float nd = dist2(nx, ny, en[i].x, en[i].y);
      if (nd < 0.45f * 0.45f && nd < dist2(px, py, en[i].x, en[i].y)) return true;
    }
    return false;
  }
  void movePlayer(float dx, float dy) {
    if (freeAt(px + dx, py, 0.22f) && !monsterBlocks(px + dx, py)) px += dx;
    if (freeAt(px, py + dy, 0.22f) && !monsterBlocks(px, py + dy)) py += dy;
  }
  static bool sees(float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay, d = sqrtf(dx * dx + dy * dy);
    int n = (int)(d / 0.12f) + 1;
    for (int i = 1; i < n; i++) if (isWall((int)(ax + dx * i / n), (int)(ay + dy * i / n))) return false;
    return true;
  }

  static Hit cast(float ox, float oy, float dx, float dy) {
    int mx = (int)ox, my = (int)oy;
    float ddx = dx == 0 ? 1e30f : absf(1.f / dx), ddy = dy == 0 ? 1e30f : absf(1.f / dy);
    int sx, sy; float sdx, sdy;
    if (dx < 0) { sx = -1; sdx = (ox - mx) * ddx; } else { sx = 1; sdx = (mx + 1.f - ox) * ddx; }
    if (dy < 0) { sy = -1; sdy = (oy - my) * ddy; } else { sy = 1; sdy = (my + 1.f - oy) * ddy; }
    int side = 0;
    for (int i = 0; i < 40; i++) {
      if (sdx < sdy) { sdx += ddx; mx += sx; side = 0; } else { sdy += ddy; my += sy; side = 1; }
      if (isWall(mx, my)) break;
    }
    Hit h; h.mx = mx; h.my = my; h.side = side;
    h.dist = side == 0 ? sdx - ddx : sdy - ddy;
    if (h.dist < 0.01f) h.dist = 0.01f;
    float wx = side == 0 ? oy + h.dist * dy : ox + h.dist * dx;
    h.u = wx - floorf(wx);
    return h;
  }

  void computePaths() {
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) dist[y][x] = 99;
    int sx = (int)px, sy = (int)py;
    if (isWall(sx, sy)) return;
    int qx[MW * MH], qy[MW * MH], head = 0, tail = 0;
    dist[sy][sx] = 0; qx[tail] = sx; qy[tail++] = sy;
    static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
    while (head < tail) {
      int x = qx[head], y = qy[head++];
      for (int k = 0; k < 4; k++) {
        int nx = x + DX[k], ny = y + DY[k];
        if (isWall(nx, ny) || dist[ny][nx] != 99) continue;
        dist[ny][nx] = (int8_t)(dist[y][x] + 1); qx[tail] = nx; qy[tail++] = ny;
      }
    }
  }

  void hurtPlayer(int dmg) {
    hp -= dmg; hurt = 0.25f;
    if (hp <= 0) { hp = 0; dead = true; sfx::emit(sfx::LOSE); }
    else sfx::emit(sfx::HURT);
  }

  void shoot() {
    ammo--; cool = 0.4f; flash = 0.07f; recoil = 0.14f;
    sfx::emit(sfx::SHOT);
    float dx = cosf(ang), dy = sinf(ang);
    Hit w = cast(px, py, dx, dy);
    int best = -1; float bf = w.dist;
    for (int i = 0; i < NE; i++) {
      if (en[i].state == 2) continue;
      float rx = en[i].x - px, ry = en[i].y - py;
      float f = rx * dx + ry * dy, lat = -rx * dy + ry * dx;
      if (f < 0.15f || f > bf || absf(lat) > 0.3f) continue;
      best = i; bf = f;
    }
    if (best >= 0) {
      Enemy& e = en[best];
      e.hp -= 10 + rng.below(8); e.pain = 0.25f; e.state = 1;
      if (e.hp <= 0) { e.state = 2; kills++; sfx::emit(sfx::MONSTER_DIE); }
      else sfx::emit(sfx::MONSTER_PAIN);
    }
    for (int i = 0; i < NE; i++) if (en[i].state == 0 && dist2(en[i].x, en[i].y, px, py) < 9 * 9) en[i].state = 1;   // шум выстрела будит соседей
  }

  void stepEnemy(int idx, float dt) {
    Enemy& e = en[idx];
    e.cool -= dt; e.melee -= dt;
    if (e.pain > 0) e.pain -= dt;
    if (e.atk > 0) e.atk -= dt;
    float dx = px - e.x, dy = py - e.y, d = sqrtf(dx * dx + dy * dy) + 0.001f;
    bool los = sees(e.x, e.y, px, py);
    if (e.state == 0) { if (los && d < 12) e.state = 1; return; }
    if (e.pain > 0) return;                                    // оглушён
    float mx = 0, my = 0;
    if (los) { if (d > 2.4f) { mx = dx / d; my = dy / d; } }
    else {
      int tx = (int)e.x, ty = (int)e.y;
      if (!isWall(tx, ty)) {
        static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
        int best = dist[ty][tx], bx = -1, by = -1;
        for (int k = 0; k < 4; k++) {
          int nx = tx + DX[k], ny = ty + DY[k];
          if (!isWall(nx, ny) && dist[ny][nx] < best) { best = dist[ny][nx]; bx = nx; by = ny; }
        }
        if (bx >= 0) {
          float cx = bx + 0.5f - e.x, cy = by + 0.5f - e.y, cl = sqrtf(cx * cx + cy * cy) + 0.001f;
          mx = cx / cl; my = cy / cl;
        } else { mx = dx / d; my = dy / d; }
      }
    }
    tryMove(e.x, e.y, mx * 1.25f * dt, my * 1.25f * dt, 0.2f);
    for (int j = 0; j < NE; j++) if (j != idx && en[j].state != 2) {       // не слипаться друг с другом
      float ox = e.x - en[j].x, oy = e.y - en[j].y, od = sqrtf(ox * ox + oy * oy) + 0.001f;
      if (od < 0.5f) tryMove(e.x, e.y, ox / od * 1.0f * dt, oy / od * 1.0f * dt, 0.2f);
    }
    if (los && d < 10 && e.cool <= 0) {
      for (Ball& b : balls) if (!b.used) {
        sfx::emit(sfx::FIREBALL);
        b.used = true; b.x = e.x; b.y = e.y; b.vx = dx / d * 4.2f; b.vy = dy / d * 4.2f; b.life = 4.f;
        break;
      }
      e.cool = rng.range(1.6f, 3.0f); e.atk = 0.4f;
    }
    if (d < 0.9f && e.melee <= 0) { hurtPlayer(6); e.melee = 0.8f; }
  }

  // ---------------------------------------------------------------- рисование
  static void vseg(Gfx& g, int x, int y0, int y1, uint16_t c) {
    if (y0 < 0) y0 = 0;
    if (y1 > VH) y1 = VH;
    if (y1 > y0) g.fillRect(x, y0, COLW, y1 - y0, c);
  }

  void drawView(Gfx& g) {
    for (int i = 0; i < 8; i++) {                               // потолок и пол полосами — «глубина» без текстур
      int y0 = i * (VH / 16), y1 = (i + 1) * (VH / 16);
      g.fillRect(0, y0, W, y1 - y0, shade(52, 52, 64, 0.45f + 0.07f * i));
      g.fillRect(0, VH / 2 + (7 - i) * (VH / 16), W, VH / 16, shade(92, 70, 52, 0.45f + 0.07f * i));
    }
    float dx = cosf(ang), dy = sinf(ang), plx = -dy * 0.66f, ply = dx * 0.66f;
    static const uint8_t BASE[4][3] = {{0, 0, 0}, {150, 62, 46}, {112, 112, 124}, {72, 112, 78}};
    for (int c = 0; c < COLS; c++) {
      float cam = 2.f * c / (float)COLS - 1.f;
      Hit h = cast(px, py, dx + plx * cam, dy + ply * cam);
      zbuf[c] = h.dist;
      int lh = (int)(VH / h.dist), y0 = VH / 2 - lh / 2, x = c * COLW;
      int type = 1 + (h.mx * 7 + h.my * 13) % 3;
      float k = clampf(1.3f - h.dist * 0.11f, 0.15f, 1.f) * (h.side ? 0.72f : 1.f);
      const uint8_t* B = BASE[type];
      if (lh < 28) { vseg(g, x, y0, y0 + lh, shade(B[0], B[1], B[2], k)); continue; }
      for (int r = 0; r < 4; r++) {                             // 4 ряда кирпичей со сдвигом
        int ya = y0 + lh * r / 4, yb = y0 + lh * (r + 1) / 4;
        float uu = h.u * 2.f + ((r & 1) ? 0.5f : 0.f);
        float fr = uu - floorf(uu);
        bool mortar = fr < 0.06f;
        float var = 0.92f + 0.08f * (float)(((int)floorf(uu) * 5 + r * 3 + h.mx + h.my) & 3) / 3.f;
        vseg(g, x, ya, yb, mortar ? shade(B[0], B[1], B[2], k * 0.45f) : shade(B[0], B[1], B[2], k * var));
        vseg(g, x, yb - 1, yb, shade(B[0], B[1], B[2], k * 0.45f));
      }
    }
  }

  static int segsFor(const Sprite& s, float u, Seg* o) {
    int n = 0;
    #define ADD(V0, V1, CR, CG, CB) do { o[n].v0 = (V0); o[n].v1 = (V1); o[n].r = (CR); o[n].g = (CG); o[n].b = (CB); n++; } while (0)
    switch (s.kind) {
      case K_IMP:
        if ((u >= 0.28f && u < 0.46f) || (u > 0.54f && u <= 0.72f)) ADD(0.66f, 1.0f, 105, 45, 30);
        if (u >= 0.22f && u <= 0.78f) ADD(0.30f, 0.68f, 150, 75, 40);
        if (u > 0.46f && u < 0.54f) ADD(0.36f, 0.64f, 118, 50, 30);
        if ((u >= 0.06f && u < 0.22f) || (u > 0.78f && u <= 0.94f)) { if (s.atk) ADD(0.14f, 0.42f, 135, 62, 36); else ADD(0.32f, 0.62f, 135, 62, 36); }
        if (u >= 0.34f && u <= 0.66f) ADD(0.08f, 0.32f, 168, 98, 56);
        if ((u >= 0.34f && u < 0.41f) || (u > 0.59f && u <= 0.66f)) ADD(0.0f, 0.10f, 228, 228, 208);
        if ((u >= 0.40f && u < 0.47f) || (u > 0.53f && u <= 0.60f)) ADD(0.16f, 0.21f, 255, 235, 70);
        if (u > 0.43f && u < 0.57f) ADD(0.25f, 0.285f, 40, 10, 10);
        break;
      case K_CORPSE:
        ADD(0.45f, 1.0f, 100, 35, 28);
        if (u > 0.15f && u < 0.85f) ADD(0.25f, 0.6f, 135, 55, 35);
        if (u > 0.35f && u < 0.65f) ADD(0.08f, 0.35f, 160, 90, 55);
        break;
      case K_BALL: {
        float ux = u * 2.f - 1.f, h1 = sqrtf(clampf(1.f - ux * ux, 0.f, 1.f));
        ADD(0.5f - 0.5f * h1, 0.5f + 0.5f * h1, 255, 120, 20);
        if (absf(ux) < 0.6f) { float q = ux / 0.6f, h2 = 0.6f * sqrtf(clampf(1.f - q * q, 0.f, 1.f)); ADD(0.5f - 0.5f * h2, 0.5f + 0.5f * h2, 255, 235, 140); }
        break;
      }
      case K_MED:
        if (u >= 0.1f && u <= 0.9f) ADD(0.2f, 1.0f, 225, 225, 225);
        if (u > 0.4f && u < 0.6f) ADD(0.32f, 0.88f, 200, 20, 20);
        if (u > 0.25f && u < 0.75f) ADD(0.5f, 0.7f, 200, 20, 20);
        break;
      default:  // K_AMMO
        if (u >= 0.15f && u <= 0.85f) { ADD(0.3f, 1.0f, 200, 170, 40); ADD(0.55f, 0.68f, 90, 70, 10); }
        break;
    }
    #undef ADD
    return n;
  }

  void drawSprites(Gfx& g) {
    float dx = cosf(ang), dy = sinf(ang), plx = -dy * 0.66f, ply = dx * 0.66f;
    float inv = 1.f / (plx * dy - dx * ply);
    Sprite list[NE + NB + NPICKS]; int n = 0;
    #define PUSH(X, Y, KIND, HF, WF, ZO, ATK, PAIN) do { \
      float rx = (X) - px, ry = (Y) - py; \
      float tx = inv * (dy * rx - dx * ry), ty = inv * (-ply * rx + plx * ry); \
      if (ty > 0.15f) { Sprite& s = list[n++]; s.depth = ty; s.tx = tx; s.kind = (KIND); s.hf = (HF); s.wf = (WF); s.zoff = (ZO); s.atk = (ATK); s.pain = (PAIN); } \
    } while (0)
    for (const Pick& k : pk) if (k.used) PUSH(k.x, k.y, k.type ? K_AMMO : K_MED, 0.25f, 0.32f, 0.f, false, false);
    for (const Enemy& e : en) {
      if (e.state == 2) PUSH(e.x, e.y, K_CORPSE, 0.22f, 0.8f, 0.f, false, false);
      else PUSH(e.x, e.y, K_IMP, 0.85f, 0.62f, 0.f, e.atk > 0, e.pain > 0);
    }
    for (const Ball& b : balls) if (b.used) PUSH(b.x, b.y, K_BALL, 0.24f, 0.24f, 0.38f, false, false);
    #undef PUSH
    for (int i = 1; i < n; i++) { Sprite t = list[i]; int j = i - 1; while (j >= 0 && list[j].depth < t.depth) { list[j + 1] = list[j]; j--; } list[j + 1] = t; }   // дальние первыми

    for (int i = 0; i < n; i++) {
      const Sprite& s = list[i];
      float wallH = VH / s.depth;
      int cx = (int)(W / 2.f * (1.f + s.tx / s.depth));
      int sw = (int)(wallH * s.wf), sh = (int)(wallH * s.hf);
      if (sw < 2 || sh < 2) continue;
      int bottom = VH / 2 + (int)(wallH * (0.5f - s.zoff)), top = bottom - sh, x0 = cx - sw / 2;
      float k = s.kind == K_BALL ? 1.f : clampf(1.35f - s.depth * 0.09f, 0.35f, 1.f);
      int xa = x0 < 0 ? 0 : x0, xb = x0 + sw > W ? W : x0 + sw;
      for (int px2 = xa & ~1; px2 < xb; px2 += COLW) {
        if (px2 < 0 || px2 >= W || zbuf[px2 / COLW] <= s.depth) continue;
        float u = (px2 + 1 - x0) / (float)sw;
        if (u < 0.f || u > 1.f) continue;
        Seg sg[8]; int m = segsFor(s, u, sg);
        for (int q = 0; q < m; q++) {
          int r = sg[q].r, gg = sg[q].g, b = sg[q].b;
          if (s.pain) { r = (r + 255) / 2; gg = (gg + 255) / 2; b = (b + 255) / 2; }
          vseg(g, px2, top + (int)(sg[q].v0 * sh), top + (int)(sg[q].v1 * sh), shade(r, gg, b, k));
        }
      }
    }
  }

  void drawWeapon(Gfx& g) {
    float rc = recoil > 0 ? recoil / 0.14f : 0.f;
    int y0 = VH - 52 + (int)(rc * 12);
    if (flash > 0) {
      g.fillCircle(120, y0 - 8, 16, rgb(255, 200, 70));
      g.fillCircle(120, y0 - 8, 9, rgb(255, 255, 210));
    }
    g.fillRect(108, y0, 24, 60, rgb(64, 64, 72));
    g.fillRect(110, y0, 5, 60, rgb(112, 112, 124));
    g.fillRect(124, y0, 8, 60, rgb(40, 40, 46));
    g.fillRect(116, y0 - 5, 8, 6, rgb(40, 40, 46));
    g.fillRect(98, y0 + 26, 44, 40, rgb(96, 62, 40));
    g.fillRect(98, y0 + 26, 44, 3, rgb(130, 90, 60));
    const uint16_t ch = rgb(240, 240, 240);                        // прицел
    g.fillRect(118, VH / 2 - 8, 4, 1, ch); g.fillRect(118, VH / 2 + 7, 4, 1, ch);
    g.fillRect(111, VH / 2, 6, 1, ch); g.fillRect(123, VH / 2, 6, 1, ch);
  }

  void drawMinimap(Gfx& g) {
    const int cs = 3, x0 = W - 4 - MW * cs, y0 = 4;
    g.fillRect(x0 - 1, y0 - 1, MW * cs + 2, MH * cs + 2, rgb(0, 0, 0));
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) if (DMAP[y][x] == '#') g.fillRect(x0 + x * cs, y0 + y * cs, cs, cs, rgb(80, 84, 100));
    for (const Enemy& e : en) if (e.state != 2) g.fillRect(x0 + (int)(e.x * cs) - 1, y0 + (int)(e.y * cs) - 1, 2, 2, C_FOE);
    g.fillRect(x0 + (int)(px * cs) - 1, y0 + (int)(py * cs) - 1, 3, 3, C_ME);
    g.line(x0 + (int)(px * cs), y0 + (int)(py * cs), x0 + (int)((px + cosf(ang) * 1.5f) * cs), y0 + (int)((py + sinf(ang) * 1.5f) * cs), C_ME);
  }

  void drawHud(Gfx& g) {
    const uint16_t bg = rgb(28, 28, 34);
    g.fillRect(0, VH, W, H - VH, bg);
    g.fillRect(0, VH, W, 2, rgb(70, 70, 82));
    char s[24];
    snprintf(s, sizeof s, "HP %d", hp);       g.text(s, 8, VH + 8, hp < 30 ? C_FOE : C_ME, bg, 4, ALIGN_LEFT);
    snprintf(s, sizeof s, "AM %d", ammo);     g.text(s, 112, VH + 8, ammo < 6 ? C_FOE : C_GOLD, bg, 4, ALIGN_LEFT);
    snprintf(s, sizeof s, "%d/%d", kills, NE); g.text(s, 232, VH + 8, C_TEXT, bg, 4, ALIGN_RIGHT);
  }
};

// ============================================================================= RACING (вид сверху)
const int NW = 14;                       // точек осевой линии трассы (замкнутая петля)
const float RS = 1.5f;                   // масштаб трассы
const float WPTS[NW][2] = {{200, 60}, {330, 50}, {420, 100}, {440, 200}, {380, 270}, {300, 250}, {260, 320},
                           {320, 400}, {250, 450}, {140, 430}, {70, 360}, {110, 280}, {60, 200}, {90, 110}};
const float RHW = 30.f;                  // половина ширины дороги
const float RWALL = 64.f;                // дальше от осевой — отбойник
const int LAPS = 3, NCARS = 4;

inline float WX(int i) { return WPTS[i % NW][0] * RS; }
inline float WY(int i) { return WPTS[i % NW][1] * RS; }

struct Car { float x, y, a, vx, vy, nitro, flame, skill, lane, prog; int next, cross; bool done; };

class Racing : public Solo {
 public:
  Racing() : cd(0), time(0), lapStart(0), bestLap(0), bumpCool(0), done(false), nitroPrev(false), place(1), lastCnt(-1), camX(0), camY(0) { memset(cars, 0, sizeof cars); }
  const char* name() const override { return "RACING"; }
  bool over() const override { return done; }

  void reset(uint32_t seed) override {
    rng.seed(seed);
    memset(cars, 0, sizeof cars);
    float dx = WX(0) - WX(NW - 1), dy = WY(0) - WY(NW - 1), dl = sqrtf(dx * dx + dy * dy);
    dx /= dl; dy /= dl;
    static const float SK[NCARS] = {1.f, 0.80f, 0.87f, 0.93f}, LN[NCARS] = {0, -10, 0, 10};
    static const int ROW[NCARS] = {1, 0, 1, 0}, COL[NCARS] = {-1, 1, 1, -1};      // игрок — второй ряд
    for (int i = 0; i < NCARS; i++) {
      float back = 105.f + 38.f * ROW[i], side = 15.f * COL[i];
      cars[i].x = WX(0) - dx * back - dy * side; cars[i].y = WY(0) - dy * back + dx * side;
      cars[i].a = atan2f(dy, dx); cars[i].nitro = 1.f; cars[i].skill = SK[i]; cars[i].lane = LN[i];
    }
    cd = 3.2f; time = 0; lapStart = 0; done = false; place = 1;
    lastCnt = -1; bumpCool = 0; nitroPrev = false; sfx::engine(0);
    camX = cars[0].x - W / 2; camY = cars[0].y - H / 2;
  }

  void step(float dt, const Pad& p) override {
    if (done) { sfx::engine(0); return; }
    if (bumpCool > 0) bumpCool -= dt;
    for (Car& c : cars) if (c.flame > 0) c.flame -= dt;
    if (cd > 0) {
      cd -= dt;
      int cnt = (int)ceilf(cd - 0.2f); if (cnt < 0) cnt = 0; if (cnt > 3) cnt = 3;   // те же цифры, что рисует draw()
      if (cnt != lastCnt) { lastCnt = cnt; sfx::emit(cnt > 0 ? sfx::BEEP : sfx::GO); }
      sfx::engine(30);
      return;
    }
    time += dt;
    drive(cars[0], dt, p.lx, p.ly, p.a || p.b);
    {
      float sp = sqrtf(cars[0].vx * cars[0].vx + cars[0].vy * cars[0].vy);
      sfx::engine(30 + (int)clampf(sp, 0.f, 225.f));
      bool nit = cars[0].flame > 0;
      if (nit && !nitroPrev) sfx::emit(sfx::NITRO);
      nitroPrev = nit;
    }
    for (int i = 1; i < NCARS; i++) { float st, gs; aiInput(cars[i], st, gs); drive(cars[i], dt, st, gs, false); }
    for (int i = 0; i < NCARS; i++) for (int j = i + 1; j < NCARS; j++) if (bump(cars[i], cars[j]) && i == 0 && bumpCool <= 0) { sfx::emit(sfx::BUMP); bumpCool = 0.3f; }
    for (Car& c : cars) checkpoint(c);
    for (Car& c : cars) updateProg(c);
    if (cars[0].cross > LAPS) { done = true; place = rankOf(0); sfx::engine(0); sfx::emit(place <= 2 ? sfx::WIN : sfx::LOSE); }
    float tx = cars[0].x + cars[0].vx * 0.3f - W / 2, ty = cars[0].y + cars[0].vy * 0.3f - H / 2;   // камера чуть смотрит вперёд
    camX += (tx - camX) * clampf(dt * 6.f, 0.f, 1.f); camY += (ty - camY) * clampf(dt * 6.f, 0.f, 1.f);
  }

  void draw(Gfx& g) override {
    g.fillRect(0, 0, W, H, rgb(70, 74, 96));
    thick(g, RHW + 34, rgb(46, 112, 62), true);
    thick(g, RHW + 5, rgb(200, 50, 50), true);
    for (int i = 0; i < NW; i++) {                                   // белые полосы бордюра
      float x0 = WX(i), y0 = WY(i), dx = WX(i + 1) - x0, dy = WY(i + 1) - y0, L = sqrtf(dx * dx + dy * dy);
      dx /= L; dy /= L;
      for (float t = 0; t < L; t += 32.f) {
        float cx = x0 + dx * (t + 8) - camX, cy = y0 + dy * (t + 8) - camY;
        if (cx < -40 || cy < -40 || cx > W + 40 || cy > H + 40) continue;
        rotRect(g, cx, cy, dx, dy, -8, -(RHW + 5), 8, RHW + 5, rgb(235, 235, 235));
      }
    }
    thick(g, RHW, rgb(74, 76, 84), true);
    for (int i = 0; i < NW; i++) {                                   // осевая пунктиром
      float x0 = WX(i), y0 = WY(i), dx = WX(i + 1) - x0, dy = WY(i + 1) - y0, L = sqrtf(dx * dx + dy * dy);
      dx /= L; dy /= L;
      for (float t = 10; t < L - 10; t += 30.f) {
        float cx = x0 + dx * (t + 5) - camX, cy = y0 + dy * (t + 5) - camY;
        if (cx < -20 || cy < -20 || cx > W + 20 || cy > H + 20) continue;
        rotRect(g, cx, cy, dx, dy, -5, -1, 5, 1, rgb(220, 200, 90));
      }
    }
    drawStartLine(g);
    for (int i = NCARS - 1; i >= 0; i--) {
      static const uint16_t COL[NCARS] = {rgb(91, 227, 164), rgb(255, 107, 107), rgb(90, 150, 255), rgb(255, 170, 60)};
      drawCar(g, cars[i], COL[i]);
    }
    drawHud(g);
    if (cd > 0) {
      int cnt = (int)ceilf(cd - 0.2f); if (cnt < 0) cnt = 0; if (cnt > 3) cnt = 3;
      char s[8]; snprintf(s, sizeof s, "%d", cnt);
      const uint16_t bg = rgb(10, 13, 19);
      g.fillRect(90, 90, 60, 40, bg);
      g.text(cd > 0.2f ? s : "GO!", 120, 97, cd > 0.2f ? C_GOLD : C_ME, bg, 4, ALIGN_CENTER);
    }
    if (done) {
      static const char* const PL[4] = {"1ST PLACE!", "2ND PLACE", "3RD PLACE", "4TH PLACE"};
      char a[32], b[32]; fmtTime(a, sizeof a, "Time ", time); fmtTime(b, sizeof b, "Best lap ", bestLap);
      banner(g, rgb(26, 33, 48), place == 1 ? C_GOLD : C_DIM, PL[place - 1], place == 1 ? C_GOLD : C_TEXT, a, bestLap > 0 ? b : nullptr);
    }
  }

 private:
  Car cars[NCARS];
  float cd, time, lapStart, bestLap, bumpCool;
  bool done, nitroPrev;
  int place, lastCnt;
  float camX, camY;
  Rng rng;

  static void fmtTime(char* o, size_t cap, const char* pre, float t) { snprintf(o, cap, "%s%d:%04.1f", pre, (int)t / 60, t - 60.f * ((int)t / 60)); }

  // Ближайшая точка осевой линии: расстояние и точка
  static float nearest(float x, float y, float& nx, float& ny) {
    float best = 1e30f; nx = x; ny = y;
    for (int i = 0; i < NW; i++) {
      float ax = WX(i), ay = WY(i), bx = WX(i + 1) - ax, by = WY(i + 1) - ay;
      float t = clampf(((x - ax) * bx + (y - ay) * by) / (bx * bx + by * by), 0.f, 1.f);
      float px = ax + bx * t, py = ay + by * t, d = dist2(x, y, px, py);
      if (d < best) { best = d; nx = px; ny = py; }
    }
    return sqrtf(best);
  }

  void drive(Car& c, float dt, float steer, float gas, bool boost) {
    float nx = c.x, ny = c.y, d = nearest(c.x, c.y, nx, ny);
    bool grass = d > RHW;
    float fx = cosf(c.a), fy = sinf(c.a);
    float fwd = c.vx * fx + c.vy * fy, lat = -c.vx * fy + c.vy * fx;
    float maxV = grass ? 75.f : 175.f;
    float acc = gas > 0 ? gas * 150.f : gas * 200.f;
    if (boost && c.nitro > 0 && gas > 0.1f) { acc += 220.f; maxV += grass ? 0.f : 60.f; c.nitro -= dt * 0.4f; c.flame = 0.1f; }
    else if (c.nitro < 1.f) c.nitro = c.nitro + dt * 0.07f > 1.f ? 1.f : c.nitro + dt * 0.07f;
    if (c.nitro < 0) c.nitro = 0;
    fwd += acc * dt;
    fwd -= fwd * (grass ? 2.4f : 0.5f) * dt;
    if (fwd > maxV) fwd -= (fwd - maxV) * clampf(6.f * dt, 0.f, 1.f);
    if (fwd < -55.f) fwd = -55.f;
    if (gas == 0 && absf(fwd) < 4.f) fwd = 0;
    lat *= expf(-(grass ? 3.f : 5.5f) * dt);                       // боковое сцепление: лёгкий занос
    c.a += steer * 2.6f * dt * clampf(fwd / 60.f, -1.f, 1.f) * (1.f - 0.3f * clampf(absf(fwd) / 230.f, 0.f, 1.f));
    fx = cosf(c.a); fy = sinf(c.a);
    c.vx = fx * fwd - fy * lat; c.vy = fy * fwd + fx * lat;
    c.x += c.vx * dt; c.y += c.vy * dt;
    d = nearest(c.x, c.y, nx, ny);
    if (d > RWALL) {                                               // отбойник
      float ux = (c.x - nx) / d, uy = (c.y - ny) / d;
      c.x = nx + ux * RWALL; c.y = ny + uy * RWALL;
      float vn = c.vx * ux + c.vy * uy;
      if (vn > 25.f && &c == &cars[0] && bumpCool <= 0) { sfx::emit(sfx::BUMP); bumpCool = 0.3f; }
      if (vn > 0) { c.vx -= 1.3f * vn * ux; c.vy -= 1.3f * vn * uy; }
      c.vx *= 0.85f; c.vy *= 0.85f;
    }
  }

  static bool bump(Car& a, Car& b) {
    float dx = b.x - a.x, dy = b.y - a.y, d2 = dx * dx + dy * dy;
    if (d2 >= 13.f * 13.f || d2 < 1e-4f) return false;
    float d = sqrtf(d2), ux = dx / d, uy = dy / d, push = (13.f - d) * 0.5f;
    a.x -= ux * push; a.y -= uy * push; b.x += ux * push; b.y += uy * push;
    a.vx *= 0.96f; a.vy *= 0.96f; b.vx *= 0.96f; b.vy *= 0.96f;
    return true;
  }

  void aiInput(const Car& c, float& steer, float& gas) const {
    int n = c.next, n1 = (n + 1) % NW, p0 = (n + NW - 1) % NW;
    float dx = WX(n1) - WX(n), dy = WY(n1) - WY(n), dl = sqrtf(dx * dx + dy * dy);
    float tx = WX(n) - dy / dl * c.lane, ty = WY(n) + dx / dl * c.lane;
    float want = atan2f(ty - c.y, tx - c.x), diff = wrapPi(want - c.a);
    steer = clampf(diff * 2.4f, -1.f, 1.f);
    float in = atan2f(WY(n) - WY(p0), WX(n) - WX(p0)), out = atan2f(dy, dx);
    float sharp = clampf(absf(wrapPi(out - in)) / 1.0f, 0.f, 1.f);            // насколько резкий поворот впереди
    float target = 175.f * c.skill * (1.f - 0.5f * sharp) * (1.f - 0.3f * clampf(absf(diff), 0.f, 1.f));
    float speed = c.vx * cosf(c.a) + c.vy * sinf(c.a);
    gas = clampf((target - speed) / 30.f, -0.8f, 1.f);
  }

  void checkpoint(Car& c) {
    if (c.done) return;
    if (dist2(c.x, c.y, WX(c.next), WY(c.next)) > 60.f * 60.f) return;
    if (c.next == 0) {
      c.cross++;
      if (&c == &cars[0] && c.cross >= 2) {                         // круг пройден
        float lt = time - lapStart;
        if (bestLap <= 0 || lt < bestLap) bestLap = lt;
        if (c.cross <= LAPS) sfx::emit(sfx::LAP);
      }
      if (&c == &cars[0]) lapStart = time;
    }
    c.next = (c.next + 1) % NW;
  }
  void updateProg(Car& c) {
    float d = sqrtf(dist2(c.x, c.y, WX(c.next), WY(c.next)));
    c.prog = c.cross * NW + c.next - clampf(d / 200.f, 0.f, 0.99f);
  }
  int rankOf(int i) const { int r = 1; for (int j = 0; j < NCARS; j++) if (j != i && cars[j].prog > cars[i].prog) r++; return r; }

  // толстая ломаная: прямоугольники по сегментам + круги в стыках; отсекаем всё, что далеко от экрана
  void thick(Gfx& g, float hw, uint16_t col, bool joints) {
    for (int i = 0; i < NW; i++) {
      float x0 = WX(i) - camX, y0 = WY(i) - camY, x1 = WX(i + 1) - camX, y1 = WY(i + 1) - camY;
      float mx = (x0 + x1) / 2, my = (y0 + y1) / 2, dx = x1 - x0, dy = y1 - y0, L = sqrtf(dx * dx + dy * dy);
      if (absf(mx - W / 2) < L / 2 + hw + 175 && absf(my - H / 2) < L / 2 + hw + 175) rotRect(g, mx, my, dx / L, dy / L, -L / 2, -hw, L / 2, hw, col);
      if (joints && absf(x0 - W / 2) < hw + 175 && absf(y0 - H / 2) < hw + 175) g.fillCircle(iround(x0), iround(y0), (int)hw, col);
    }
  }

  void drawStartLine(Gfx& g) {
    float dx = WX(0) - WX(NW - 1), dy = WY(0) - WY(NW - 1), dl = sqrtf(dx * dx + dy * dy);
    dx /= dl; dy /= dl;
    float cx = WX(0) - camX, cy = WY(0) - camY;
    if (cx < -60 || cy < -60 || cx > W + 60 || cy > H + 60) return;
    rotRect(g, cx, cy, dx, dy, -4, -RHW, 4, RHW, rgb(20, 20, 24));
    for (int i = 0; i < 8; i++) for (int k = 0; k < 2; k++) if ((i + k) & 1) rotRect(g, cx, cy, dx, dy, -4 + 4 * k, -RHW + i * (RHW / 4), 4 * k, -RHW + (i + 1) * (RHW / 4), rgb(240, 240, 240));
  }

  void drawCar(Gfx& g, const Car& c, uint16_t col) {
    float sx = c.x - camX, sy = c.y - camY;
    if (sx < -30 || sy < -30 || sx > W + 30 || sy > H + 30) return;
    float cc = cosf(c.a), s = sinf(c.a);
    if (c.flame > 0) rotRect(g, sx, sy, cc, s, -16, -2.5f, -8, 2.5f, rgb(255, 170, 40));
    rotRect(g, sx, sy, cc, s, -7, -6.5f, -3, -4.5f, rgb(16, 16, 18)); rotRect(g, sx, sy, cc, s, -7, 4.5f, -3, 6.5f, rgb(16, 16, 18));
    rotRect(g, sx, sy, cc, s, 3, -6.5f, 7, -4.5f, rgb(16, 16, 18));   rotRect(g, sx, sy, cc, s, 3, 4.5f, 7, 6.5f, rgb(16, 16, 18));
    rotRect(g, sx, sy, cc, s, -9, -4.5f, 9, 4.5f, col);
    rotRect(g, sx, sy, cc, s, -2, -3.f, 4, 3.f, rgb(30, 40, 60));
  }

  void drawHud(Gfx& g) {
    const uint16_t bg = rgb(10, 13, 19);
    char s[32];
    int lap = cars[0].cross < 1 ? 1 : (cars[0].cross > LAPS ? LAPS : cars[0].cross);
    snprintf(s, sizeof s, "LAP %d/%d", lap, LAPS);
    g.fillRect(0, 0, 70, 18, bg); g.text(s, 4, 1, C_TEXT, bg, 2, ALIGN_LEFT);
    snprintf(s, sizeof s, "POS %d/%d", rankOf(0), NCARS);
    g.fillRect(W - 76, 0, 76, 18, bg); g.text(s, W - 4, 1, C_GOLD, bg, 2, ALIGN_RIGHT);
    float speed = sqrtf(cars[0].vx * cars[0].vx + cars[0].vy * cars[0].vy);
    snprintf(s, sizeof s, "%d km/h", (int)(speed * 0.8f));
    g.fillRect(0, H - 34, 70, 34, bg); g.text(s, 4, H - 32, C_TEXT, bg, 1, ALIGN_LEFT);
    g.fillRect(4, H - 18, 60, 8, rgb(40, 46, 60));
    g.fillRect(4, H - 18, (int)(60 * cars[0].nitro), 8, cars[0].nitro > 0.2f ? rgb(255, 170, 40) : C_FOE);
    g.text("NITRO", 4, H - 10, C_DIM, bg, 1, ALIGN_LEFT);
    fmtTime(s, sizeof s, "", time);
    g.fillRect(W - 66, H - 18, 66, 18, bg); g.text(s, W - 4, H - 17, C_TEXT, bg, 2, ALIGN_RIGHT);
  }
};

Pong  gPong;
Tanks gTanks;
Doom  gDoom;
Racing gRacing;

}  // namespace

Solo& solo(int index) {
  switch (index) {
    case 0: return gPong;
    case 1: return gTanks;
    case 2: return gDoom;
    default: return gRacing;
  }
}

}  // namespace mini
