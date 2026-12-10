// Проверка одиночных игр без железа: боты проходят Pong / Tanks / Doom, кадры сохраняются в PPM.
//   g++ -std=gnu++11 -O1 -Wall -Wextra -Isrc test/mini_test.cpp -o /tmp/mini_test && /tmp/mini_test [папка_для_кадров]
// Файл подключает minigames.cpp напрямую, чтобы боты видели внутреннее состояние игр.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
#include <vector>
#include <algorithm>
#define private public
#include "../src/minigames.cpp"
#undef private
using namespace mini;

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); fails++; } } while (0)

// Буфер кадра в памяти; текст рисуется прямоугольниками (шрифта нет — нужна только раскладка)
struct FB : Gfx {
  uint16_t px[W * H];
  long outOfRange = 0;
  void put(int x, int y, uint16_t c) { if (x >= 0 && y >= 0 && x < W && y < H) px[y * W + x] = c; }
  void fillRect(int x, int y, int w, int h, uint16_t c) override {
    if (w < 0 || h < 0) { outOfRange++; return; }
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) put(i, j, c);
  }
  void line(int x0, int y0, int x1, int y1, uint16_t c) override {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int i = 0; i < 1000; i++) {
      put(x0, y0, c);
      if (x0 == x1 && y0 == y1) break;
      int e2 = 2 * err;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }
  void fillCircle(int x, int y, int r, uint16_t c) override {
    for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) if (i * i + j * j <= r * r) put(x + i, y + j, c);
  }
  static float edge(int ax, int ay, int bx, int by, int cx, int cy) { return (float)((bx - ax) * (cy - ay) - (by - ay) * (cx - ax)); }
  void fillTri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) override {
    int minx = std::min(x0, std::min(x1, x2)), maxx = std::max(x0, std::max(x1, x2));
    int miny = std::min(y0, std::min(y1, y2)), maxy = std::max(y0, std::max(y1, y2));
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++) {
      float a = edge(x0, y0, x1, y1, x, y), b = edge(x1, y1, x2, y2, x, y), d = edge(x2, y2, x0, y0, x, y);
      if ((a >= 0 && b >= 0 && d >= 0) || (a <= 0 && b <= 0 && d <= 0)) put(x, y, c);
    }
  }
  void text(const char* s, int x, int y, uint16_t fg, uint16_t bg, int font, int align) override {
    int cw = font == 1 ? 6 : (font == 2 ? 8 : 14), ch = font == 1 ? 8 : (font == 2 ? 16 : 26);
    int n = (int)strlen(s), w = n * cw;
    int x0 = align == ALIGN_CENTER ? x - w / 2 : (align == ALIGN_RIGHT ? x - w : x);
    if (bg != fg) fillRect(x0, y, w, ch, bg);
    for (int i = 0; i < n; i++) if (s[i] != ' ') fillRect(x0 + i * cw + 1, y + ch / 4, cw - 2, ch / 2, fg);
  }
  void save(const char* path) const {
    FILE* f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
      uint16_t c = px[i];
      uint8_t rgb3[3] = {(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
      fwrite(rgb3, 1, 3, f);
    }
    fclose(f);
  }
};
static FB fb;
static const char* outDir = nullptr;
static void shot(Solo& s, const char* name) {
  s.draw(fb);
  if (outDir) { char p[256]; snprintf(p, sizeof p, "%s/%s.ppm", outDir, name); fb.save(p); }
}

static Pad pad(float lx = 0, float ly = 0, float rx = 0, float ry = 0, bool a = false, bool b = false) {
  Pad p; p.lx = lx; p.ly = ly; p.rx = rx; p.ry = ry; p.a = a; p.b = b; p.aEdge = false; p.bEdge = false; return p;
}
static float turnTo(float cur, float want) { return clampf(wrapPi(want - cur) * 4.f, -1.f, 1.f); }

// ------------------------------------------------------------------ Pong
static void testPong() {
  Pong& g = gPong; const int f0 = fails;
  // 1) бот ведёт ракетку за мячом: партия должна закончиться (и он обычно побеждает или борется)
  g.reset(1);
  float t = 0; bool shotTaken = false;
  while (!g.over() && t < 600) {
    float want = g.by + (g.ps % 2 ? 16.f : -16.f);   // бьём краем ракетки — острый угол, соперник не успевает
    g.step(1 / 30.f, pad(0, clampf((g.py - want) / 10.f, -1, 1)));
    t += 1 / 30.f;
    if (!shotTaken && t > 8) { shot(g, "pong_play"); shotTaken = true; }
  }
  CHECK(g.over(), "Pong: партия с ботом не закончилась за 10 минут");
  printf("Pong (бот следит за мячом): %d:%d за %.0f с\n", g.ps, g.as, t);
  shot(g, "pong_over");
  // 2) без ввода проигрываем
  g.reset(2); t = 0;
  while (!g.over() && t < 600) { g.step(1 / 30.f, pad()); t += 1 / 30.f; }
  CHECK(g.over() && g.as == WIN_SCORE, "Pong: без ввода должен выиграть соперник");
  // 3) мяч всегда в поле, скорость ограничена
  g.reset(3);
  for (int i = 0; i < 20000 && !g.over(); i++) {
    g.step(1 / 30.f, pad(0, sinf(i * 0.05f)));
    CHECK(g.by >= 0 && g.by <= H, "Pong: мяч вне поля по Y");
    CHECK(g.speed <= 330.5f, "Pong: скорость выше лимита");
    if (fails != f0) break;
  }
  // 4) медленные кадры (dt=0.05) не дают проскочить ракетку
  g.reset(4); g.state = 1; g.bx = 40; g.by = g.py; g.bvx = -330; g.bvy = 0; g.speed = 330;
  for (int i = 0; i < 4; i++) g.step(0.05f, pad());
  CHECK(g.bvx > 0, "Pong: мяч проскочил ракетку при большом dt");
}

// ------------------------------------------------------------------ Tanks
static void testTanks() {
  Tanks& g = gTanks; const int f0 = fails;
  // карта: все пустые клетки достижимы из точки старта игрока
  int seen[TN][TN]; memset(seen, 0, sizeof seen);
  std::vector<int> q; q.push_back(13 * TN + 1); seen[13][1] = 1;
  for (size_t i = 0; i < q.size(); i++) {
    int x = q[i] % TN, y = q[i] / TN; const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int k = 0; k < 4; k++) { int nx = x + dx[k], ny = y + dy[k]; if (TMAP[ny][nx] != '#' && !seen[ny][nx]) { seen[ny][nx] = 1; q.push_back(ny * TN + nx); } }
  }
  for (int y = 0; y < TN; y++) { CHECK((int)strlen(TMAP[y]) == TN, "Tanks: неверная длина строки карты"); for (int x = 0; x < TN; x++) CHECK(TMAP[y][x] == '#' || seen[y][x], "Tanks: недостижимая клетка"); }

  // бот: едет к ближайшему врагу, целится, стреляет
  g.reset(7);
  float t = 0; int maxWave = 1; bool s1 = false, s2 = false;
  while (!g.over() && t < 240) {
    const Tank* tg = nullptr; float bd = 1e9f;
    for (const Tank& e : g.en) if (e.used) { float d = dist2(e.x, e.y, g.pl.x, g.pl.y); if (d < bd) { bd = d; tg = &e; } }
    Pad p = pad();
    if (tg) {
      float dx = tg->x - g.pl.x, dy = tg->y - g.pl.y, d = sqrtf(bd);
      float ax = dx / (d + 0.01f), ay = dy / (d + 0.01f);
      p.rx = ax; p.ry = -ay;                                   // целимся в цель (стик: вправо +, вверх +)
      if (d > 70) {                                            // едем по клеткам к цели через путь игрока->цель не умеем: идём напрямую, стены обойдёт скольжение
        p.lx = ax; p.ly = -ay;
      } else { p.lx = -ay * 0.7f; p.ly = -ax * 0.7f; }         // вблизи — кружим
    }
    g.step(1 / 30.f, p); t += 1 / 30.f;
    if (g.wave > maxWave) maxWave = g.wave;
    if (!s1 && t > 3) { shot(g, "tanks_play"); s1 = true; }
    if (!s2 && g.banner_ > 0 && g.wave >= 2) { shot(g, "tanks_wave"); s2 = true; }
    for (const Tank& e : g.en) if (e.used) CHECK(e.x > 0 && e.x < W && e.y > 0 && e.y < H, "Tanks: враг вышел за карту");
    if (fails != f0) break;
  }
  printf("Tanks (бот): волна %d, очки %d, %s за %.0f с\n", g.wave, g.score, g.dead ? "погиб" : "жив", t);
  CHECK(maxWave >= 2, "Tanks: бот не прошёл ни одной волны");
  shot(g, "tanks_end");
  // без ввода — рано или поздно погибаем
  g.reset(8); t = 0;
  while (!g.over() && t < 900) { g.step(1 / 30.f, pad()); t += 1 / 30.f; }
  CHECK(g.dead, "Tanks: стоящий на месте игрок должен проиграть");
  printf("Tanks (без ввода): погиб на волне %d через %.0f с\n", g.wave, t);
  shot(g, "tanks_over");
}

// ------------------------------------------------------------------ Doom
static void testDoom() {
  Doom& g = gDoom; const int f0 = fails;
  // карта: размер строк, спавны/подборы на пустых клетках и достижимы
  int seen[MH][MW]; memset(seen, 0, sizeof seen);
  std::vector<int> q; q.push_back(1 * MW + 1); seen[1][1] = 1;
  for (size_t i = 0; i < q.size(); i++) {
    int x = q[i] % MW, y = q[i] / MW; const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int k = 0; k < 4; k++) { int nx = x + dx[k], ny = y + dy[k]; if (!Doom::isWall(nx, ny) && !seen[ny][nx]) { seen[ny][nx] = 1; q.push_back(ny * MW + nx); } }
  }
  for (int y = 0; y < MH; y++) { CHECK((int)strlen(DMAP[y]) == MW, "Doom: неверная длина строки карты"); for (int x = 0; x < MW; x++) CHECK(DMAP[y][x] == '#' || seen[y][x], "Doom: недостижимая клетка"); }
  for (int i = 0; i < NSPAWNS; i++) CHECK(!Doom::isWall(SPAWNS[i][0], SPAWNS[i][1]), "Doom: спавн в стене");
  for (int i = 0; i < NPICKS; i++) CHECK(!Doom::isWall(PICKS[i][0], PICKS[i][1]), "Doom: предмет в стене");
  CHECK(NSPAWNS >= NE, "Doom: мало точек спавна");

  // бот: идёт к ближайшему живому монстру по клеткам (BFS), доворачивает, стреляет, когда монстр в прицеле
  g.reset(11);
  float t = 0; bool s1 = false, s2 = false, s3 = false; int maxHurtFrames = 0, frame = 0; (void)maxHurtFrames;
  while (!g.over() && t < 600) {
    int target = -1; float bd = 1e9f;
    for (int i = 0; i < NE; i++) if (g.en[i].state != 2) { float d = dist2(g.en[i].x, g.en[i].y, g.px, g.py); if (d < bd) { bd = d; target = i; } }
    Pad p = pad();
    if (target >= 0) {
      Enemy& e = g.en[target];
      float want;
      if (Doom::sees(g.px, g.py, e.x, e.y)) want = atan2f(e.y - g.py, e.x - g.px);
      else {                                                    // BFS от монстра, шаг в соседнюю клетку с меньшим расстоянием
        int d[MH][MW]; for (auto& r : d) for (int& v : r) v = 999;
        std::vector<int> qq; int ex = (int)e.x, ey = (int)e.y; d[ey][ex] = 0; qq.push_back(ey * MW + ex);
        for (size_t i = 0; i < qq.size(); i++) {
          int x = qq[i] % MW, y = qq[i] / MW; const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
          for (int k = 0; k < 4; k++) { int nx = x + dx[k], ny = y + dy[k]; if (!Doom::isWall(nx, ny) && d[ny][nx] == 999) { d[ny][nx] = d[y][x] + 1; qq.push_back(ny * MW + nx); } }
        }
        int cx = (int)g.px, cy = (int)g.py, bx = cx, by = cy;
        const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) { int nx = cx + dx[k], ny = cy + dy[k]; if (!Doom::isWall(nx, ny) && d[ny][nx] < d[by][bx]) { bx = nx; by = ny; } }
        want = atan2f(by + 0.5f - g.py, bx + 0.5f - g.px);
      }
      float diff = wrapPi(want - g.ang);
      p.lx = turnTo(g.ang, want);
      if (fabsf(diff) < 0.7f) p.ly = 1.f;
      if (fabsf(diff) < 0.05f && Doom::sees(g.px, g.py, e.x, e.y)) p.b = true;
      if (g.ammo == 0) p.b = false;
    }
    g.step(1 / 30.f, p); t += 1 / 30.f;
    if (g.hurt > 0) maxHurtFrames++;
    if (getenv("DOOM_TRACE") && frame % 15 == 0) { printf("t=%.1f pos=%.2f,%.2f ang=%.2f hp=%d ammo=%d kills=%d lx=%.2f ly=%.2f b=%d tgt=%d awake=", t, g.px, g.py, g.ang, g.hp, g.ammo, g.kills, p.lx, p.ly, p.b, target); for (int i = 0; i < NE; i++) printf("%d", g.en[i].state); printf("\n"); }
    if (frame++ % 6 == 0) g.draw(fb);                        // рисуем регулярно: заполняет zbuf и ловит падения в отрисовке
    if (!s1 && t > 1.0f) { shot(g, "doom_start"); s1 = true; }
    if (!s2 && g.kills >= 2 && g.flash > 0) { shot(g, "doom_fight"); s2 = true; }
    if (!s3 && g.hurt > 0 && g.kills >= 1) { shot(g, "doom_hurt"); s3 = true; }
    CHECK(!Doom::isWall((int)g.px, (int)g.py), "Doom: игрок в стене");
    for (int i = 0; i < NE; i++) CHECK(!Doom::isWall((int)g.en[i].x, (int)g.en[i].y), "Doom: монстр в стене");
    for (int c = 0; c < COLS && fails == f0; c++) CHECK(g.zbuf[c] > 0, "Doom: zbuf не заполнен");
    if (fails != f0) break;
  }
  printf("Doom (бот): убито %d/%d, hp %d, патронов %d, %s за %.0f с\n", g.kills, NE, g.hp, g.ammo, g.won ? "победа" : (g.dead ? "смерть" : "не закончил"), t);
  CHECK(g.kills >= 4, "Doom: бот убил меньше 4 монстров — игра слишком трудна или ломана");
  shot(g, "doom_end");
  // без ввода: спящие монстры не должны нападать, пока не увидели игрока
  g.reset(12);
  for (int i = 0; i < 300; i++) g.step(1 / 30.f, pad());
  CHECK(!g.dead, "Doom: на стартовой позиции игрока убивают за 10 секунд");
  // смерть и победа выставляют over()
  g.reset(13); g.hp = 5; g.hurtPlayer(10); CHECK(g.over() && g.dead, "Doom: смерть не зафиксирована");
  g.reset(14); for (int i = 0; i < NE; i++) g.en[i].state = 2; g.kills = NE; g.step(0.03f, pad()); CHECK(g.over() && g.won, "Doom: победа не зафиксирована");
  shot(g, "doom_win");
  g.reset(15); g.hp = 0; g.dead = true; shot(g, "doom_dead");
}


// ------------------------------------------------------------------ Racing
static void testRacing() {
  Racing& g = gRacing; const int f0 = fails;
  // трасса: несмежные участки осевой не ближе ширины дороги (иначе машины будут ездить «через» соседний участок)
  float minGap = 1e9f;
  for (int i = 0; i < NW; i++) for (int j = i + 2; j < NW; j++) {
    if (i == 0 && j == NW - 1) continue;
    for (int k = 0; k <= 10; k++) {                      // точки сегмента i против ближайшей точки на сегменте j
      float px = WX(i) + (WX(i + 1) - WX(i)) * k / 10.f, py = WY(i) + (WY(i + 1) - WY(i)) * k / 10.f, nx, ny;
      float ax = WX(j), ay = WY(j), bx = WX(j + 1) - ax, by = WY(j + 1) - ay;
      float t = clampf(((px - ax) * bx + (py - ay) * by) / (bx * bx + by * by), 0.f, 1.f);
      nx = ax + bx * t; ny = ay + by * t;
      minGap = std::min(minGap, sqrtf(dist2(px, py, nx, ny)));
    }
  }
  printf("Racing: минимальный зазор между участками трассы %.0f px (ширина дороги %.0f)\n", minGap, 2 * RHW);
  CHECK(minGap > 2 * RHW + 20, "Racing: участки трассы слишком близко");

  // бот-игрок: тот же алгоритм, что у соперников, но на полную скорость и с нитро
  g.reset(21);
  float t = 0; bool s1 = false, s2 = false; int frame = 0;
  while (!g.over() && t < 300) {
    float st, gs; g.aiInput(g.cars[0], st, gs);
    g.cars[0].skill = 1.0f;
    g.step(1 / 30.f, pad(st, gs, 0, 0, false, t > 5 && (int)t % 7 < 2));
    t += 1 / 30.f;
    if (frame++ % 10 == 0) g.draw(fb);
    if (!s1 && t > 1.5f) { shot(g, "race_countdown"); s1 = true; }
    if (!s2 && g.cars[0].cross >= 2 && t > 20) { shot(g, "race_play"); s2 = true; }
    for (const Car& c : g.cars) { CHECK(c.x > -50 && c.x < 800 && c.y > -50 && c.y < 800, "Racing: машина вылетела из мира"); }
    if (fails != f0) break;
  }
  printf("Racing (бот): %s, место %d, время %.1f с, лучший круг %.1f с; круги соперников: %d %d %d\n", g.over() ? "финиш" : "НЕ финишировал",
         g.place, g.time, g.bestLap, g.cars[1].cross, g.cars[2].cross, g.cars[3].cross);
  CHECK(g.over(), "Racing: бот не финишировал за 5 минут");
  CHECK(g.time > 20 && g.time < 150, "Racing: время гонки неправдоподобно");
  for (int i = 1; i < NCARS; i++) CHECK(g.cars[i].cross >= LAPS - 1, "Racing: соперник застрял и не едет по кругу");
  shot(g, "race_over");
  // стоим на месте — не финишируем, ничего не ломается
  g.reset(22);
  for (int i = 0; i < 30 * 40; i++) g.step(1 / 30.f, pad());
  CHECK(!g.over(), "Racing: гонка закончилась без участия игрока");
  // выезд на траву замедляет, отбойник не пускает дальше
  g.reset(23); g.cd = 0;
  for (int i = 0; i < 30 * 8; i++) g.step(1 / 30.f, pad(0, 1.f));          // газ в одну сторону прямо в отбойник
  float nx, ny; float d = Racing::nearest(g.cars[0].x, g.cars[0].y, nx, ny);
  CHECK(d <= RWALL + 0.5f, "Racing: машина проехала сквозь отбойник");
  // гонка с «пробуксовкой»: большой dt не ломает физику
  g.reset(24); g.cd = 0;
  for (int i = 0; i < 200; i++) { g.step(0.05f, pad(sinf(i * 0.3f), 1.f, 0, 0, true)); CHECK(g.cars[0].x == g.cars[0].x, "Racing: NaN в координатах"); }
}

// Счётчик звуковых событий: боты должны вызывать нужные звуки (проверка, что хуки реально подключены в логике)
static int sfxCount[sfx::COUNT];
static int engineCalls = 0, engineLast = -1;
static void onPlay(int id) { if (id > 0 && id < sfx::COUNT) sfxCount[id]++; }
static void onEngine(int lv) { engineCalls++; engineLast = lv; }

int main(int argc, char** argv) {
  outDir = argc > 1 ? argv[1] : nullptr;
  sfx::hooks().play = onPlay; sfx::hooks().engine = onEngine;
  testPong();
  testTanks();
  testDoom();
  testRacing();
  CHECK(fb.outOfRange == 0, "Gfx: отрицательные размеры прямоугольников");
  static const struct { int id; const char* name; } NEED[] = {
    {sfx::PONG_PADDLE, "PONG_PADDLE"}, {sfx::PONG_WALL, "PONG_WALL"}, {sfx::POINT_UP, "POINT_UP"}, {sfx::POINT_DOWN, "POINT_DOWN"},
    {sfx::WIN, "WIN"}, {sfx::LOSE, "LOSE"}, {sfx::SHOT, "SHOT"}, {sfx::SHOT_ENEMY, "SHOT_ENEMY"}, {sfx::HIT, "HIT"}, {sfx::BOOM, "BOOM"},
    {sfx::BOOM_BIG, "BOOM_BIG"}, {sfx::HURT, "HURT"}, {sfx::PICKUP, "PICKUP"}, {sfx::WAVE, "WAVE"}, {sfx::MONSTER_PAIN, "MONSTER_PAIN"},
    {sfx::MONSTER_DIE, "MONSTER_DIE"}, {sfx::FIREBALL, "FIREBALL"}, {sfx::BEEP, "BEEP"}, {sfx::GO, "GO"}, {sfx::LAP, "LAP"}, {sfx::NITRO, "NITRO"}};
  for (auto& n : NEED) { if (!sfxCount[n.id]) { printf("FAIL: за все партии ботов не было звука %s\n", n.name); fails++; } }
  printf("Звуки: BEEP %d, GO %d, LAP %d, NITRO %d, BUMP %d; вызовов engine: %d\n", sfxCount[sfx::BEEP], sfxCount[sfx::GO], sfxCount[sfx::LAP], sfxCount[sfx::NITRO], sfxCount[sfx::BUMP], engineCalls);
  CHECK(sfxCount[sfx::BEEP] >= 3 && sfxCount[sfx::GO] >= 1, "Racing: обратный отсчёт без сигналов");
  CHECK(engineCalls > 100, "Racing: мотор не обновляется");
  printf(fails ? "ПРОВАЛЕНО: %d\n" : "OK\n", fails);
  return fails ? 1 : 0;
}
