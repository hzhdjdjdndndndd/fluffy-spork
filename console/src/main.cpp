// Мини-консоль ESP32-S3: музыкальный плеер для браузера + игры с человеком за консолью.
//
//   телефон/ноутбук ──Wi-Fi──► ESP32 ──► веб-страница (web/index.html, вшита в прошивку)
//                                    ├─► /upload, /api/tracks, /stream  — музыка (Range, перемотка работает)
//                                    └─► /ws                            — игры (arena/космос), игрок №1 — сама консоль
//   Одиночные игры (Pong, Tanks, Doom) живут только на консоли: логика и рисование — minigames.cpp, меню — uiTask.
//
// Потоки:   async_tcp (ядро 0) — сеть;   tickTask (ядро 1) — игровая физика 30 Гц и рассылка;
//           uiTask (ядро 1) — кнопки и экран.   Общие данные игры защищены мьютексом gm.
#include <Arduino.h>
#include <esp_system.h>
#include "config.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <FS.h>
#include <FFat.h>
#if USE_SD
#include <SD.h>
#include <SPI.h>
#endif
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <memory>
#include <vector>
#include <algorithm>
#include "game.h"
#include "minigames.h"
#include "sfx.h"
#include "audio.h"
#include "web_index.h"

using namespace arena;

// QEMU_TEST=1 (окружение [env:qemu]): без Wi-Fi, экрана, SD/FFat, I2S и стиков — ничего этого в QEMU нет.
// Вместо этого одиночные игры прогоняются скриптовым вводом, итоги и счётчики звуков печатаются в Serial.
#ifndef QEMU_TEST
#define QEMU_TEST 0
#endif

// ===================================================================== хранилище
static fs::FS* MFS = nullptr;
static uint32_t nextSeq = 1;

#if USE_SD
static SPIClass sdSpi(HSPI);
#endif

static uint64_t fsTotal() {
#if USE_SD
  return SD.totalBytes();
#else
  return FFat.totalBytes();
#endif
}
static uint64_t fsFree() {
#if USE_SD
  return SD.totalBytes() - SD.usedBytes();
#else
  return FFat.freeBytes();
#endif
}

static const char* EXTS[] = {"mp3", "m4a", "aac", "ogg", "opus", "wav", "flac", "webm"};
static bool extOk(const String& e) {
  for (auto x : EXTS) if (e == x) return true;
  return false;
}
static const char* mimeFor(const String& e) {
  if (e == "mp3") return "audio/mpeg";
  if (e == "m4a") return "audio/mp4";
  if (e == "aac") return "audio/aac";
  if (e == "ogg" || e == "opus") return "audio/ogg";
  if (e == "wav") return "audio/wav";
  if (e == "flac") return "audio/flac";
  return "audio/webm";
}
// id трека вида t000123.mp3 — только такие имена принимаем из сети (защита от ../)
static bool validId(const String& id) {
  if (id.length() < 11 || id.length() > 12 || id[0] != 't' || id[7] != '.') return false;
  for (int i = 1; i <= 6; i++) if (id[i] < '0' || id[i] > '9') return false;
  return extOk(id.substring(8));
}
static String baseName(const String& path) {
  int s = path.lastIndexOf('/');
  return s >= 0 ? path.substring(s + 1) : path;
}
static String baseOf(const String& id) { return id.substring(0, id.lastIndexOf('.')); }

static bool storageBegin() {
#if USE_SD
  sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, sdSpi, 20000000)) return false;
  MFS = &SD;
#else
  if (!FFat.begin(true)) return false;   // при первом запуске раздел форматируется (~10 с)
  MFS = &FFat;
#endif
  if (!MFS->exists("/m")) MFS->mkdir("/m");
  return true;
}

// Список файлов в /m; заодно чистит недокачанные .part и находит следующий номер
static std::vector<String> scanLibrary(bool cleanup) {
  std::vector<String> names, parts;
  File dir = MFS->open("/m");
  if (dir) {
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      String n = baseName(String(f.name()));
      if (n.endsWith(".part")) parts.push_back(n);
      else names.push_back(n);
    }
    dir.close();
  }
  if (cleanup) for (auto& p : parts) MFS->remove("/m/" + p);
  std::sort(names.begin(), names.end());
  return names;
}
static void initSeq() {
  for (auto& n : scanLibrary(true)) if (n.length() >= 7 && n[0] == 't') nextSeq = std::max<uint32_t>(nextSeq, n.substring(1, 7).toInt() + 1);
}

static void jsonEscape(Print& out, const String& s) {
  for (size_t i = 0; i < s.length(); i++) {
    unsigned char c = s[i];
    if (c == '"' || c == '\\') { out.print('\\'); out.print((char)c); }
    else if (c < 0x20) out.print(' ');
    else out.print((char)c);
  }
}
static String readTitle(const String& id) {
  File f = MFS->open("/m/" + baseOf(id) + ".txt", "r");
  String t;
  if (f) { t = f.readString(); f.close(); }
  t.trim();
  return t.length() ? t : baseOf(id);
}

// ===================================================================== игра + мьютекс
static Game game;
static SemaphoreHandle_t gm;
struct Lock { Lock() { xSemaphoreTake(gm, portMAX_DELAY); } ~Lock() { xSemaphoreGive(gm); } };
static int consoleSlot = 0;
static volatile uint8_t consoleKeys = 0;
static AsyncWebSocket ws("/ws");
static AsyncWebServer server(80);
static DNSServer dns;

static void clientId(AsyncWebSocketClient* c, char* out) { snprintf(out, ID_BYTES, "w%u", (unsigned)(c->id() % 10000)); }

static void onWs(AsyncWebSocket*, AsyncWebSocketClient* c, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  char id[ID_BYTES]; clientId(c, id);
  if (type == WS_EVT_CONNECT) {
    char lobby[1024]; int slot; size_t n;
    { Lock l; slot = game.addPlayer(id); n = game.writeLobby(lobby, sizeof lobby); }
    if (slot < 0) { c->text("{\"t\":\"full\"}"); c->close(); return; }
    char w[48]; snprintf(w, sizeof w, "{\"t\":\"welcome\",\"id\":\"%s\"}", id);
    c->text(w);
    if (n) c->text(lobby, n);
  } else if (type == WS_EVT_DISCONNECT) {
    Lock l; game.removePlayer(id);                       // события разошлёт tickTask
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo* info = (AwsFrameInfo*)arg;
    if (!(info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT && len < 256)) return;
    JsonDocument doc;
    if (deserializeJson(doc, data, len)) return;
    const char* t = doc["t"] | "";
    Lock l;
    int s = game.find(id);
    if (s < 0) return;
    if (!strcmp(t, "join"))       game.setName(s, doc["name"] | "");
    else if (!strcmp(t, "ready")) game.setReady(s, doc["v"] | false);
    else if (!strcmp(t, "game"))  game.setMode(!strcmp(doc["v"] | "", "space") ? MODE_SPACE : MODE_ARENA);
    else if (!strcmp(t, "input")) {
      uint8_t k = 0;
      for (JsonVariant v : doc["keys"].as<JsonArray>()) {
        const char* n = v | "";
        if (!strcmp(n, "left")) k |= KEY_LEFT; else if (!strcmp(n, "right")) k |= KEY_RIGHT;
        else if (!strcmp(n, "up")) k |= KEY_UP; else if (!strcmp(n, "fire")) k |= KEY_FIRE;
      }
      game.setKeys(s, k);
    }
  }
}

// 30 Гц: физика + рассылка событий и состояния
static void tickTask(void*) {
  static char bStart[512], bWin[96], bLobby[1024], bState[3072];
  TickType_t last = xTaskGetTickCount();
  uint32_t t0 = micros();
  for (;;) {
    vTaskDelayUntil(&last, pdMS_TO_TICKS(33));
    uint32_t now = micros(); float dt = (now - t0) / 1e6f; t0 = now;
    if (dt > 0.06f) dt = 0.06f;
    uint8_t ev; size_t nStart = 0, nWin = 0, nLobby = 0, nState = 0; bool end;
    {
      Lock l;
      game.setKeys(consoleSlot, consoleKeys);
      game.step(dt);
      ev = game.takeEvents();
      if (ev & EV_START)  nStart = game.writeStart(bStart, sizeof bStart);
      if (ev & EV_WINNER) nWin = game.writeWinner(bWin, sizeof bWin);
      if (ev & EV_LOBBY)  nLobby = game.writeLobby(bLobby, sizeof bLobby);
      if (game.phase == PHASE_PLAYING) nState = game.writeState(bState, sizeof bState);
      end = ev & EV_END;
    }
    if (!ws.count()) continue;
    if (nStart) ws.textAll(bStart, nStart);
    if (nWin)   ws.textAll(bWin, nWin);
    if (end)    ws.textAll("{\"t\":\"end\"}");
    if (nLobby) ws.textAll(bLobby, nLobby);
    if (nState) ws.textAll(bState, nState);
  }
}

// ===================================================================== музыка (HTTP)
static void sendIndex(AsyncWebServerRequest* req) {
  auto* r = req->beginResponse("text/html", WEB_INDEX_GZ_LEN, [](uint8_t* b, size_t max, size_t idx) -> size_t {
    size_t n = std::min(max, WEB_INDEX_GZ_LEN - idx);
    memcpy_P(b, WEB_INDEX_GZ + idx, n);
    return n;
  });
  r->addHeader("Content-Encoding", "gzip");
  r->addHeader("Cache-Control", "no-cache");
  req->send(r);
}

static void apiTracks(AsyncWebServerRequest* req) {
  auto* r = req->beginResponseStream("application/json");
  r->print('[');
  bool first = true;
  for (auto& n : scanLibrary(false)) {
    if (!validId(n)) continue;
    File f = MFS->open("/m/" + n, "r");
    if (!f) continue;
    if (!first) r->print(',');
    first = false;
    r->printf("{\"id\":\"%s\",\"size\":%u,\"title\":\"", n.c_str(), (unsigned)f.size());
    jsonEscape(*r, readTitle(n));
    r->print("\"}");
    f.close();
  }
  r->print(']');
  req->send(r);
}

static void apiInfo(AsyncWebServerRequest* req) {
  char b[160];
  snprintf(b, sizeof b, "{\"total\":%llu,\"free\":%llu,\"ip\":\"%s\"}",
           (unsigned long long)fsTotal(), (unsigned long long)fsFree(), WiFi.softAPIP().toString().c_str());
  req->send(200, "application/json", b);
}

// Отдаёт файл с поддержкой Range — без него браузер не умеет перематывать.
static void apiStream(AsyncWebServerRequest* req) {
  String id = req->hasParam("id") ? req->getParam("id")->value() : "";
  if (!validId(id)) { req->send(400, "text/plain", "bad id"); return; }
  auto f = std::make_shared<File>(MFS->open("/m/" + id, "r"));
  if (!*f) { req->send(404, "text/plain", "not found"); return; }
  size_t size = f->size(), start = 0, end = size ? size - 1 : 0;
  bool partial = false;
  if (req->hasHeader("Range")) {
    String r = req->header("Range");           // "bytes=START-END" | "bytes=START-" | "bytes=-N"
    int dash = r.indexOf('-');
    if (r.startsWith("bytes=") && dash > 6) {
      String a = r.substring(6, dash), b = r.substring(dash + 1);
      if (a.length()) { start = (size_t)a.toInt(); if (b.length()) end = std::min((size_t)b.toInt(), end); }
      else if (b.length()) { size_t n = (size_t)b.toInt(); start = n > size ? 0 : size - n; }
      if (start >= size || start > end) {
        auto* r416 = req->beginResponse(416, "text/plain", "range");
        r416->addHeader("Content-Range", "bytes */" + String((unsigned)size));
        req->send(r416); return;
      }
      partial = true;
    }
  }
  size_t len = size ? end - start + 1 : 0;
  auto* resp = req->beginResponse(mimeFor(id.substring(8)), len, [f, start](uint8_t* buf, size_t max, size_t index) -> size_t {
    if (!*f) return 0;
    size_t pos = start + index;
    if ((size_t)f->position() != pos) f->seek(pos);
    return f->read(buf, max);
  });
  resp->addHeader("Accept-Ranges", "bytes");
  if (partial) {
    resp->setCode(206);
    resp->addHeader("Content-Range", "bytes " + String((unsigned)start) + "-" + String((unsigned)end) + "/" + String((unsigned)size));
  }
  req->send(resp);
}

// Загрузка: POST /upload?ext=mp3&title=Название  (multipart, один файл).
// Файл пишется как /m/tNNNNNN.part и переименовывается по окончании: оборванная загрузка не оставляет мусора.
// Настоящее название лежит в /m/tNNNNNN.txt — так кириллица не ломает имена файлов FAT.
static void onUploadBody(AsyncWebServerRequest* req, const String&, size_t index, uint8_t* data, size_t len, bool final) {
  if (index == 0) {
    String ext = req->hasParam("ext") ? req->getParam("ext")->value() : "";
    ext.toLowerCase();
    if (!extOk(ext)) return;
    if ((uint64_t)req->contentLength() + 8192 > fsFree()) return;
    char id[16]; snprintf(id, sizeof id, "t%06lu.%s", (unsigned long)nextSeq++, ext.c_str());
    req->_tempFile = MFS->open("/m/" + baseOf(String(id)) + ".part", "w");
    if (!req->_tempFile) return;
    req->_tempObject = strdup(id);
  }
  if (!req->_tempObject || !req->_tempFile) return;
  if (len && req->_tempFile.write(data, len) != len) {          // место кончилось
    String p = String(req->_tempFile.path());
    req->_tempFile.close(); MFS->remove(p);
    free(req->_tempObject); req->_tempObject = nullptr;
    return;
  }
  if (final) req->_tempFile.close();
}
static void onUploadDone(AsyncWebServerRequest* req) {
  const char* id = (const char*)req->_tempObject;
  if (!id) {
    bool full = (uint64_t)req->contentLength() + 8192 > fsFree();
    req->send(full ? 507 : 400, "text/plain", full ? "Не хватает места" : "Не удалось принять файл (формат?)");
    return;
  }
  String sid(id), base = baseOf(sid);
  MFS->rename("/m/" + base + ".part", "/m/" + sid);
  String title = req->hasParam("title") ? req->getParam("title")->value() : "";
  String clean;                                    // без управляющих символов, не длиннее 100 байт, без разрезания UTF-8
  for (size_t i = 0; i < title.length() && clean.length() < 100; i++) if ((uint8_t)title[i] >= 0x20) clean += title[i];
  while (clean.length() && ((uint8_t)clean[clean.length() - 1] & 0xC0) == 0x80) clean.remove(clean.length() - 1);
  if (clean.length() && (uint8_t)clean[clean.length() - 1] >= 0xC0) clean.remove(clean.length() - 1);
  File t = MFS->open("/m/" + base + ".txt", "w");
  if (t) { t.print(clean); t.close(); }
  req->send(201, "text/plain", "ok");
}

static void apiDelete(AsyncWebServerRequest* req) {
  String id = req->hasParam("id") ? req->getParam("id")->value() : "";
  if (!validId(id)) { req->send(400, "text/plain", "bad id"); return; }
  MFS->remove("/m/" + id);
  MFS->remove("/m/" + baseOf(id) + ".txt");
  req->send(200, "text/plain", "ok");
}

// ===================================================================== дисплей и кнопки
static TFT_eSPI tft;
static TFT_eSprite spr(&tft);
static const int OX = (DISP_W - WORLD) / 2, OY = (DISP_H - WORLD) / 2;
static uint16_t cBG, cWall, cMe, cFoe, cBullet, cText, cDim, cLine, cBlack;
static volatile int libCount = 0;
static volatile uint32_t freeKB = 0;

static uint16_t blend(uint16_t a, uint16_t b, int pctA) {   // смесь двух RGB565
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31, br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  return (((ar * pctA + br * (100 - pctA)) / 100) << 11) | (((ag * pctA + bg * (100 - pctA)) / 100) << 5) | ((ab * pctA + bb * (100 - pctA)) / 100);
}
static void shortName(const char* in, char* out, size_t cap) { translit(in, out, cap); }

// Пункты меню консоли: два сетевых режима (Arena / Space) и одиночные игры только на консоли
enum { SEL_ARENA = 0, SEL_SPACE = 1, SEL_SOLO0 = 2, SEL_COUNT = SEL_SOLO0 + mini::SOLO_COUNT };
static const char* const SEL_NAMES[SEL_COUNT] = {"ARENA", "SPACE", "PONG", "TANKS", "DOOM", "RACING"};
static const char* const SOLO_HELP[mini::SOLO_COUNT][4] = {
  {"Vs computer, first to 7", "Stick up/down: paddle", "", "Hold both clicks: exit"},
  {"L stick: drive", "R stick: aim + shoot", "Survive the waves", "Hold both clicks: exit"},
  {"L stick: move / turn", "R stick: strafe", "Click: shoot. Kill all!", "Hold both clicks: exit"},
  {"3 laps vs 3 cars", "L stick: steer / gas", "Any click: nitro", "Hold both clicks: exit"},
};

static void drawLobby(const Game& g, int sel) {
  spr.fillSprite(cBG);
  spr.setTextColor(cText, cBG);
  spr.drawString("CONSOLE", 8, 6, 4);
  spr.setTextColor(cMe, cBG);
  spr.drawRightString(SEL_NAMES[sel], 232, 12, 2);
  spr.drawFastHLine(0, 36, WORLD, cLine);
  int y = 44;
  if (sel >= SEL_SOLO0) {
    for (int i = 0; i < 4; i++) {
      spr.setTextColor(i == 0 ? cMe : (i == 3 ? cDim : cText), cBG);
      spr.drawString(SOLO_HELP[sel - SEL_SOLO0][i], 8, y + i * 20, 2);
    }
  } else {
    for (int i = 0; i < MAX_PLAYERS; i++) {
      const Player& p = g.players[i];
      if (!p.used || !p.joined) continue;
      char nm[40]; shortName(p.name, nm, sizeof nm);
      spr.setTextColor(cText, cBG); spr.drawString(nm, 8, y, 2);
      spr.setTextColor(p.ready ? cMe : cDim, cBG); spr.drawRightString(p.ready ? "READY" : "wait", 232, y, 2);
      y += 20;
    }
    if (g.joinedCount() < 2) { spr.setTextColor(cDim, cBG); spr.drawString("Waiting for a player...", 8, y, 2); }
  }
  spr.drawFastHLine(0, 134, WORLD, cLine);
  spr.setTextColor(cText, cBG);
  spr.drawString(sel >= SEL_SOLO0 ? "L-stick click: play" : "L-stick click: ready", 8, 140, 2);
  spr.drawString("R-stick click: game", 8, 158, 2);
  spr.drawFastHLine(0, 184, WORLD, cLine);
  spr.setTextColor(cDim, cBG);
  char l[48];
  snprintf(l, sizeof l, "Wi-Fi: %s", AP_SSID);                         spr.drawString(l, 8, 190, 2);
  snprintf(l, sizeof l, "http://%s", WiFi.softAPIP().toString().c_str()); spr.drawString(l, 8, 207, 2);
  snprintf(l, sizeof l, "Tracks: %d   Free: %u MB", (int)libCount, (unsigned)(freeKB / 1024)); spr.drawString(l, 8, 224, 1);
}

static void drawRoundScreen(const Game& g) {
  spr.fillSprite(cBlack);
  if (g.mode == MODE_SPACE) { for (int i = 0; i < 40; i++) spr.drawPixel((i * 97) % 240, (i * 53 + 17) % 240, cDim); }
  for (int i = 0; i < g.wallCount; i++) spr.fillRect(g.walls[i].x, g.walls[i].y, g.walls[i].w, g.walls[i].h, cWall);
  for (auto& a : g.rocks) {
    if (!a.used) continue;
    static const float R[4] = {0, 5, 9, 14};
    float px = 0, py = 0;
    for (int i = 0; i <= 9; i++) {                 // 9-угольник, замыкаем на 10-й точке (та же формула, что в браузере)
      float rr = R[a.size] * (0.75f + 0.25f * fabsf(sinf(a.id * 7.3f + (i % 9) * 2.1f))), t = (i % 9) / 9.0f * 6.283f;
      float x = a.x + cosf(t) * rr, y = a.y + sinf(t) * rr;
      if (i) spr.drawLine((int)px, (int)py, (int)x, (int)y, cWall);
      px = x; py = y;
    }
  }
  for (auto& b : g.bullets) if (b.used) spr.fillRect((int)b.x - 1, (int)b.y - 1, 3, 3, cBullet);
  for (int i = 0; i < MAX_PLAYERS; i++) {
    const Player& p = g.players[i];
    if (!p.used || !p.inGame || p.hp <= 0) continue;
    uint16_t c = (i == consoleSlot) ? cMe : cFoe;
    if (p.invuln > 0 && ((millis() >> 7) & 1)) c = blend(c, cBlack, 35);
    float ca = cosf(p.a), sa = sinf(p.a);
    auto rot = [&](float x, float y, int& ox, int& oy) { ox = (int)(p.x + x * ca - y * sa); oy = (int)(p.y + x * sa + y * ca); };
    int x0, y0, x1, y1, x2, y2; rot(8, 0, x0, y0); rot(-6, 6, x1, y1); rot(-6, -6, x2, y2);
    spr.fillTriangle(x0, y0, x1, y1, x2, y2, c);
    spr.fillRect((int)p.x - 9, (int)p.y - 14, 18, 3, cBlack);
    spr.fillRect((int)p.x - 9, (int)p.y - 14, 18 * p.hp / 100, 3, c);
  }
  spr.setTextColor(cText, cBlack);
  int row = 0;
  for (auto& p : g.players) if (p.used && p.inGame) {
    char nm[40], line[64]; shortName(p.name, nm, sizeof nm); snprintf(line, sizeof line, "%s %d", nm, p.score);
    spr.drawString(line, 4, 2 + row * 9, 1); row++;
  }
  char gl[16]; snprintf(gl, sizeof gl, "to %d", g.goal()); spr.drawRightString(gl, 236, 2, 1);
  if (g.phase == PHASE_OVER) {
    spr.fillRoundRect(30, 80, 180, 80, 8, cBG); spr.drawRoundRect(30, 80, 180, 80, 8, cMe);
    char nm[40]; shortName(g.winnerName, nm, sizeof nm);
    spr.setTextColor(cMe, cBG); spr.drawCentreString("WINNER", 120, 92, 4);
    spr.setTextColor(cText, cBG); spr.drawCentreString(nm, 120, 128, 2);
  }
}

static int cLX = 2048, cLY = 2048, cRX = 2048, cRY = 2048;   // центры стиков (калибровка при включении)
static int avgRead(int pin) { long s = 0; for (int i = 0; i < 16; i++) { s += analogRead(pin); delay(2); } return s / 16; }
static void calibrateSticks() { cLX = avgRead(PIN_LX); cLY = avgRead(PIN_LY); cRX = avgRead(PIN_RX); cRY = avgRead(PIN_RY); }

static uint8_t readKeys() {
  uint8_t k = 0;
  int lx = analogRead(PIN_LX) - cLX, ly = analogRead(PIN_LY) - cLY;
  int rx = analogRead(PIN_RX) - cRX, ry = analogRead(PIN_RY) - cRY;
  if (LX_INVERT) lx = -lx;
  if (LY_INVERT) ly = -ly;
  if (lx < -STICK_DEAD) k |= KEY_LEFT;
  if (lx >  STICK_DEAD) k |= KEY_RIGHT;
  if (ly < -STICK_DEAD) k |= KEY_UP;          // стик вперёд (от себя) = меньшее значение у большинства модулей
  if (abs(rx) > STICK_DEAD || abs(ry) > STICK_DEAD || !digitalRead(PIN_RSW)) k |= KEY_FIRE;
  return k;
}

// Аналоговые оси -> -1..1 с мёртвой зоной (для одиночных игр; "вперёд" и "вправо" положительные)
static float axisNorm(int raw, int center, bool inv) {
  int v = raw - center;
  if (inv) v = -v;
  if (v > -STICK_DEAD && v < STICK_DEAD) return 0.f;
  float n = (v > 0 ? v - STICK_DEAD : v + STICK_DEAD) / (float)(1900 - STICK_DEAD);
  return n > 1.f ? 1.f : (n < -1.f ? -1.f : n);
}
static mini::Pad readPad(bool a, bool b, bool aEdge, bool bEdge) {
  mini::Pad p;
  p.lx = axisNorm(analogRead(PIN_LX), cLX, LX_INVERT);
  p.ly = axisNorm(analogRead(PIN_LY), cLY, !LY_INVERT);      // у большинства модулей "вперёд" = меньшее значение
  p.rx = axisNorm(analogRead(PIN_RX), cRX, LX_INVERT);
  p.ry = axisNorm(analogRead(PIN_RY), cRY, !LY_INVERT);
  p.a = a; p.b = b; p.aEdge = aEdge; p.bEdge = bEdge;
  return p;
}

// Рисование одиночных игр прямо в общий спрайт
struct SprGfx : mini::Gfx {
  void fillRect(int x, int y, int w, int h, uint16_t c) override { spr.fillRect(x, y, w, h, c); }
  void line(int x0, int y0, int x1, int y1, uint16_t c) override { spr.drawLine(x0, y0, x1, y1, c); }
  void fillTri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) override { spr.fillTriangle(x0, y0, x1, y1, x2, y2, c); }
  void fillCircle(int x, int y, int r, uint16_t c) override { spr.fillCircle(x, y, r, c); }
  void text(const char* s, int x, int y, uint16_t fg, uint16_t bg, int font, int align) override {
    spr.setTextColor(fg, bg);
    if (align == mini::ALIGN_CENTER) spr.drawCentreString(s, x, y, font);
    else if (align == mini::ALIGN_RIGHT) spr.drawRightString(s, x, y, font);
    else spr.drawString(s, x, y, font);
  }
};

// Меню: правый клик — следующая игра, левый клик — "Готов" (Arena/Space) или "Играть" (Pong/Tanks/Doom).
// В одиночной игре: удержание обоих кликов 0.8 с — выход в меню; после конца партии левый клик — ещё раз, правый — меню.
static void uiTask(void*) {
  static Game snap;
  static SprGfx gfx;
  bool pa = false, pb = false;
  int sel = SEL_ARENA, lastMode = MODE_ARENA;
  mini::Solo* cur = nullptr;
  float exitHold = 0, overT = 0;
  uint32_t tPrev = millis();
  TickType_t last = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&last, pdMS_TO_TICKS(33));
    uint32_t nowMs = millis();
    float dt = (nowMs - tPrev) / 1000.0f; tPrev = nowMs;
    if (dt > 0.05f) dt = 0.05f;
    bool a = !digitalRead(PIN_LSW), b = !digitalRead(PIN_RSW);   // a — клик левого стика, b — правого
    bool aE = a && !pa, bE = b && !pb;
    pa = a; pb = b;

    if (cur) {                                                   // ---- идёт одиночная игра
      consoleKeys = 0;
      bool quit = false;
      exitHold = (a && b) ? exitHold + dt : 0;
      if (exitHold > 0.8f) quit = true;
      if (cur->over()) {
        overT += dt;
        if (overT > 0.8f) {
          if (aE) { cur->reset(esp_random()); overT = 0; sfx::emit(sfx::MENU_OK); }
          else if (bE) quit = true;
        }
      }
      if (quit) { cur = nullptr; exitHold = 0; sfx::engine(0); sfx::emit(sfx::MENU_MOVE); }
      else {
        cur->step(dt, readPad(a, b, aE, bE));
        cur->draw(gfx);
        if (cur->over() && overT > 0.8f) {
          spr.fillRect(0, 222, WORLD, 18, cBlack);
          spr.setTextColor(cText, cBlack);
          spr.drawCentreString("L click: again   R click: menu", 120, 226, 1);
        }
        spr.pushSprite(OX, OY);
        continue;
      }
    }

    bool startSolo = false;                                      // ---- меню / лобби
    {
      Lock l;
      if ((int)game.mode != lastMode) { lastMode = game.mode; sel = game.mode; }   // режим сменили из браузера
      if (game.phase == PHASE_LOBBY) {
        if (bE) {
          sel = (sel + 1) % SEL_COUNT;
          sfx::emit(sfx::MENU_MOVE);
          if (sel < SEL_SOLO0) { game.setMode(sel == SEL_ARENA ? MODE_ARENA : MODE_SPACE); lastMode = game.mode; }
          else game.setReady(consoleSlot, false);                // в одиночной игре консоль не участвует в сетевом раунде
        }
        if (aE) {
          if (sel < SEL_SOLO0) {
            bool nowReady = !game.players[consoleSlot].ready;
            game.setReady(consoleSlot, nowReady);
            sfx::emit(nowReady ? sfx::READY : sfx::MENU_MOVE);
          } else { game.setReady(consoleSlot, false); startSolo = true; sfx::emit(sfx::MENU_OK); }
        }
      }
      snap = game;
    }
    if (startSolo) {
      cur = &mini::solo(sel - SEL_SOLO0);
      cur->reset(esp_random());
      overT = 0; exitHold = 0; consoleKeys = 0;
      continue;
    }
    consoleKeys = readKeys();
    if (snap.phase == PHASE_LOBBY) drawLobby(snap, sel); else drawRoundScreen(snap);
    spr.pushSprite(OX, OY);
  }
}

static void splash(const char* a, const char* b = "") {
  tft.fillScreen(TFT_BLACK); tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(a, 10, DISP_H / 2 - 20, 2); tft.drawString(b, 10, DISP_H / 2 + 4, 2);
}

// ===================================================================== setup / loop
#if QEMU_TEST
static int qSfx[sfx::COUNT];
static void qOnPlay(int id) { if (id > 0 && id < sfx::COUNT) qSfx[id]++; }
static void qemuTask(void*) {
  static SprGfx gfx;
  sfx::hooks().play = qOnPlay;
  Serial.printf("[QEMU] heap free %u, psram %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getPsramSize());
  for (int round = 0;; round++) {
    for (int g = 0; g < mini::SOLO_COUNT; g++) {
      mini::Solo& s = mini::solo(g);
      s.reset(1234 + g + round);
      memset(qSfx, 0, sizeof qSfx);
      uint32_t t0 = millis();
      const int FRAMES = 450;                                 // 15 с игрового времени при 30 кадрах/с
      for (int f = 0; f < FRAMES && !s.over(); f++) {
        float t = f / 30.f;
        mini::Pad p = {};
        switch (g) {
          case 0: p.ly = sinf(t * 2.f); break;
          case 1: p.lx = cosf(t * 0.7f); p.ly = sinf(t * 0.5f); p.rx = cosf(t * 3.f); p.ry = sinf(t * 3.f); p.a = (f % 20) < 2; break;
          case 2: p.lx = 0.8f * sinf(t * 0.4f); p.ly = 0.8f; p.a = (f % 25) == 0; break;
          default: p.ly = 1.f; p.lx = 0.5f * sinf(t * 0.5f); p.b = (f % 200) < 40; break;
        }
        p.aEdge = p.a; p.bEdge = p.b;
        s.step(1 / 30.f, p);
        if (f % 30 == 0) s.draw(gfx);                        // раз в секунду рисуем в спрайт — проверка Gfx и памяти
        if (f % 60 == 0) vTaskDelay(1);                      // отдать время watchdog
      }
      int total = 0; for (int i = 1; i < sfx::COUNT; i++) total += qSfx[i];
      Serial.printf("[QEMU] %-7s over=%d  real %u ms  sound events: %d (shot %d, hit %d, boom %d, beep %d, lap %d)\n",
                    s.name(), (int)s.over(), (unsigned)(millis() - t0), total,
                    qSfx[sfx::SHOT], qSfx[sfx::HIT], qSfx[sfx::BOOM] + qSfx[sfx::BOOM_BIG], qSfx[sfx::BEEP], qSfx[sfx::LAP]);
    }
    Serial.printf("[QEMU] round %d done, heap free %u\n", round, (unsigned)ESP.getFreeHeap());
  }
}
static void qemuSetup() {
  Serial.println("[QEMU] test mode: no WiFi / display / audio / storage");
  spr.setColorDepth(16);
  if (!spr.createSprite(WORLD, WORLD)) { Serial.println("[QEMU] FAIL: no memory for sprite"); return; }
  Serial.println("[QEMU] sprite ok");
  xTaskCreatePinnedToCore(qemuTask, "qemu", 12288, nullptr, 4, nullptr, 1);
}
#endif

void setup() {
  Serial.begin(115200);
#if QEMU_TEST
  qemuSetup();
  return;
#endif
  pinMode(PIN_LSW, INPUT_PULLUP); pinMode(PIN_RSW, INPUT_PULLUP);
  analogReadResolution(12);
  calibrateSticks();
  if (PIN_BL >= 0) { pinMode(PIN_BL, OUTPUT); digitalWrite(PIN_BL, HIGH); }
  tft.init(); tft.setRotation(0);
  cBG = tft.color565(26, 33, 48); cWall = tft.color565(59, 74, 104); cMe = tft.color565(91, 227, 164); cFoe = tft.color565(255, 107, 107);
  cBullet = tft.color565(255, 209, 102); cText = tft.color565(230, 237, 247); cDim = tft.color565(132, 147, 173);
  cLine = tft.color565(44, 56, 80); cBlack = tft.color565(10, 13, 19);
  spr.setColorDepth(16);
  if (!spr.createSprite(WORLD, WORLD)) { splash("No memory for", "frame buffer"); for (;;) delay(1000); }
  splash("Starting...");
  audio::begin();                      // I2S + звуковая задача (если USE_AUDIO 1)

  gm = xSemaphoreCreateMutex();
  game.init(esp_random());
  consoleSlot = game.addPlayer("c");
  game.setName(consoleSlot, "Консоль");

  if (!storageBegin()) { splash(USE_SD ? "microSD not found" : "Flash FS error", "music disabled"); delay(2500); }
  else initSeq();

  WiFi.mode(STA_SSID[0] ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, 6, 0, 4);
  if (STA_SSID[0]) WiFi.begin(STA_SSID, STA_PASS);
  delay(200);
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
#if CAPTIVE_PORTAL
  dns.start(53, "*", WiFi.softAPIP());
#endif
  Serial.printf("AP \"%s\"  http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());

  ws.onEvent(onWs);
  server.addHandler(&ws);
  server.on("/", HTTP_GET, sendIndex);
  server.on("/api/tracks", HTTP_GET, apiTracks);
  server.on("/api/info", HTTP_GET, apiInfo);
  server.on("/api/delete", HTTP_POST, apiDelete);
  server.on("/stream", HTTP_GET, apiStream);
  server.on("/upload", HTTP_POST, onUploadDone, onUploadBody);
  server.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(204); });
  server.onNotFound([](AsyncWebServerRequest* r) {
    r->redirect("http://" + WiFi.softAPIP().toString() + "/");   // captive portal: любой адрес ведёт на страницу
  });
  server.begin();

  xTaskCreatePinnedToCore(tickTask, "tick", 6144, nullptr, 5, nullptr, 1);
  xTaskCreatePinnedToCore(uiTask, "ui", 12288, nullptr, 4, nullptr, 1);
}

void loop() {
#if QEMU_TEST
  delay(1000);
  return;
#endif
#if CAPTIVE_PORTAL
  dns.processNextRequest();
#endif
  ws.cleanupClients();
  static uint32_t t = 0;
  if (MFS && millis() - t > 5000) {     // статистика для экрана
    t = millis();
    int n = 0; for (auto& s : scanLibrary(false)) if (validId(s)) n++;
    libCount = n; freeKB = (uint32_t)(fsFree() / 1024);
  }
  delay(5);
}
