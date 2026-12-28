#include <Arduino.h>
#include <DNSServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <LittleFS.h>
#include <time.h>
#include "app.h"
#include "display.h"
#include "faces.h"
#include "media.h"

Model model;
bool recovery = false, setupMode = false;

static DNSServer dns;
static Notice notice;
static uint32_t noticeUntil = 0, ringUntil = 0, messageUntil = 0, rebootAt = 0, wifiAt = 0, faceAt = 0, drawAt = 0, apAt = 0;
static char ringTitle[24], message[48];
static bool wasUp = false, everUp = false;
static uint8_t face = FACE_WEATHER;
static int brightOverride = -1, brightShown = -1;
static const char BOOTS[] = "/boots";

static bool pending(uint32_t &until) {                   // rollover-safe "is this still active"
  if (until && int32_t(millis() - until) >= 0) until = 0;
  return until;
}
static uint32_t inMs(uint32_t ms) { return (millis() + ms) | 1; }

static String chip() { char b[5]; snprintf(b, sizeof b, "%04X", unsigned(ESP.getChipId() & 0xFFFF)); return b; }
String apName() { return "OpenCube-" + chip(); }
String apPass() { return "cube" + chip(); }

// ---- commands ----
static void ring(const char *title) { setStr(ringTitle, title); ringUntil = inMs(60000); }

bool cmdNotify(JsonObjectConst o) {
  Notice n;
  setStr(n.title, o["title"] | ""); setStr(n.text, o["text"] | "");
  if (!n.title[0] && !n.text[0]) return false;
  n.color = rgb(parseColor(o["color"], cfg.accent));
  notice = n;
  noticeUntil = inMs(constrain(o["seconds"] | 10, 1, 3600) * 1000UL);
  return true;
}
bool cmdFace(const char *name) {
  int f = faceByName(name);
  if (f < 0) return false;
  if (f != face) media::stop();
  face = f; faceAt = millis();
  return true;
}
FaceId faceNow() { return FaceId(face); }
void cmdBright(int p) { brightOverride = constrain(p, 0, 100); }
bool cmdValues(JsonArrayConst a) {
  if (a.isNull()) return false;
  for (auto &s : model.slots) s = Slot();
  int i = 0;
  for (JsonObjectConst o : a) {
    if (i >= 4) break;
    Slot &s = model.slots[i++];
    setStr(s.label, o["label"] | "");
    setStr(s.value, o["value"].as<String>().c_str());    // numbers and strings both work
    if (o["value"].isNull()) s.value[0] = 0;
    setStr(s.unit, o["unit"] | "");
    s.color = rgb(parseColor(o["color"], cfg.accent));
  }
  return true;
}
bool cmdTimer(JsonObjectConst o) {
  const char *a = o["action"] | "";
  Timer &t = model.timer;
  uint32_t now = millis();
  if (!strcmp(a, "start")) {
    int s = o["seconds"] | 0;
    if (s < 1) return false;
    t.start(s, now);
  } else if (!strcmp(a, "pomodoro")) t.startPomodoro(now);
  else if (!strcmp(a, "pause")) t.pause(now);
  else if (!strcmp(a, "resume")) t.resume(now);
  else if (!strcmp(a, "reset")) t.reset();
  else if (!strcmp(a, "dismiss")) { if (t.mode == Timer::DONE) t.reset(); }
  else return false;
  ringUntil = 0;                                         // any timer command silences the flashing
  if (!strcmp(a, "start") || !strcmp(a, "pomodoro")) cmdFace("timer");
  return true;
}
void rebootSoon() { rebootAt = inMs(1000); }

int brightNow() {
  if (model.timeOk && cfg.night && inWindow(model.hour * 60 + model.min, cfg.nightFrom, cfg.nightTo)) return cfg.nightBright;
  return brightOverride >= 0 ? brightOverride : cfg.bright;
}

void configChanged() {
  static float lat = 999, lon = 999;
  static String mq, ntp;
  model.h12 = cfg.h12; model.fahrenheit = cfg.fahrenheit; model.blink = cfg.blink; model.dateFmt = cfg.dateFmt;
  model.color = rgb(cfg.color); model.accent = rgb(cfg.accent);
  model.timer.workMin = cfg.work; model.timer.breakMin = cfg.rest;
  setStr(model.city, cfg.city);
  if (!model.city[0] && cfg.hasPlace) setStr(model.city, "My location");
  if (lat != cfg.lat || lon != cfg.lon) { lat = cfg.lat; lon = cfg.lon; weather::refresh(); }
  String m = String(cfg.mqttHost) + '|' + cfg.mqttPort + '|' + cfg.mqttUser + '|' + cfg.mqttPass + '|' + cfg.name;
  if (m != mq) { mq = m; mqtt::restart(); }
  if (ntp != cfg.ntp) { ntp = cfg.ntp; configTime(0, 0, cfg.ntp, "pool.ntp.org", "time.google.com"); }
  static bool mirror, flip, set = false;
  if (!set || mirror != cfg.mirror || flip != cfg.flip) { set = true; mirror = cfg.mirror; flip = cfg.flip; media::stop(); display::orient(mirror, flip); }
  if (face != cfg.face) { media::stop(); face = cfg.face; }
  faceAt = millis();
  brightOverride = -1;
}

// ---- time, alarms, rotation ----
static void updateClock() {
  time_t t = time(nullptr);
  model.ms = millis();
  model.timeOk = t > 1700000000;
  if (!model.timeOk) return;
  model.epoch = t;
  time_t l = t + (cfg.tzAuto ? cfg.lastTz : cfg.tzMin) * 60;
  tm d; gmtime_r(&l, &d);
  model.year = d.tm_year + 1900; model.mon = d.tm_mon + 1; model.mday = d.tm_mday; model.wday = d.tm_wday;
  model.hour = d.tm_hour; model.min = d.tm_min; model.sec = d.tm_sec;
  static int last = -1;
  int now = d.tm_hour * 60 + d.tm_min;
  if (now == last) return;
  last = now;
  for (auto &a : cfg.alarms) if (a.on && a.at == now && a.days >> d.tm_wday & 1) ring(a.label[0] ? a.label : "Alarm");
}
static void rotateFaces() {
  if (!cfg.rotate || !cfg.faces || millis() - faceAt < cfg.rotate * 1000UL) return;
  faceAt = millis();
  if (face == FACE_TIMER && (model.timer.mode == Timer::RUN || model.timer.mode == Timer::PAUSED)) return;
  for (int i = 1; i <= FACE_COUNT; i++) {
    int f = (face + i) % FACE_COUNT;
    if (cfg.faces >> f & 1) { if (f != face) media::stop(); face = f; return; }
  }
}

// ---- WiFi ----
static void startAp() {
  setupMode = true;
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();                                     // a joining station would block scans
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName(), apPass());
  dns.start(53, "*", WiFi.softAPIP());
  apAt = wifiAt = millis();
}
static void joinWifi() {
  WiFi.hostname(cfg.name);
  WiFi.begin(cfg.ssid, cfg.wifiPass);
  wifiAt = millis();
}
static void wifiLoop() {
  if (setupMode) dns.processNextRequest();
  if (recovery) {                                        // nobody came: go back to normal
    if (WiFi.softAPgetStationNum()) apAt = millis();
    if (millis() - apAt > 10 * 60000UL) { apAt = millis(); rebootSoon(); }
    return;
  }
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !wasUp) {
    if (setupMode) { dns.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); setupMode = false; }
    WiFi.setAutoReconnect(true);
    if (!everUp) {
      MDNS.begin(cfg.name); MDNS.addService("http", "tcp", 80);
      snprintf(message, sizeof message, "%s\n%s.local", WiFi.localIP().toString().c_str(), cfg.name);
      messageUntil = inMs(6000);
      everUp = true;
    }
  }
  wasUp = up;
  if (up || !cfg.ssid[0]) return;
  if (!setupMode && !everUp && millis() - wifiAt > 40000) startAp();
  // Router came back later? Retry, unless someone is using the setup page.
  if (setupMode && millis() - wifiAt > 180000 && !WiFi.softAPgetStationNum()) joinWifi();
}

static void draw() {
  if (setupMode) {
    String n = apName(), p = apPass();
    media::stop();
    return display::render([&](Canvas &c) { drawSetup(c, n.c_str(), p.c_str(), "192.168.4.1"); });
  }
  bool r = pending(ringUntil), n = pending(noticeUntil), m = pending(messageUntil);
  if (r || n || m || !everUp) media::stop();
  if (r) display::render([](Canvas &c) { drawRing(c, model, ringTitle); });
  else if (n) display::render([](Canvas &c) { drawNotice(c, model, notice); });
  else if (m) display::render([](Canvas &c) { drawMessage(c, "Connected", message, rgb(0x3DDC84)); });
  else if (!everUp) display::render([](Canvas &c) { drawMessage(c, "Connecting", cfg.ssid, 0xFFFF); });
  else if (face != FACE_PHOTOS || media::empty()) display::render([](Canvas &c) { drawFace(c, model, faceNow()); });
}

static uint8_t countBoot() {
  uint8_t n = 0;
  File f = LittleFS.open(BOOTS, "r");
  if (f) { n = f.read(); f.close(); }
  n = n < 10 ? n + 1 : 1;
  f = LittleFS.open(BOOTS, "w");
  if (f) { f.write(n); f.close(); }
  return n;
}

void setup() {
  display::begin();
  WiFi.persistent(false);
  LittleFS.begin();                                      // formats only if there is no valid filesystem
  // Three starts in a row that last under 10 seconds, from pulling the plug or from
  // crashing, lead to a bare setup mode where a firmware update is still possible.
  recovery = countBoot() >= 3;
  loadConfig();
  configChanged();
  if (recovery || !cfg.ssid[0]) startAp();
  else { WiFi.mode(WIFI_STA); joinWifi(); }
  web::begin();
}

void loop() {
  uint32_t now = millis();
  static bool stable = false;
  if (!stable && now > 10000) { stable = true; LittleFS.remove(BOOTS); }
  wifiLoop();
  web::loop();
  if (rebootAt && int32_t(now - rebootAt) >= 0) { LittleFS.remove(BOOTS); LittleFS.end(); ESP.restart(); }
  if (!recovery) { MDNS.update(); mqtt::loop(); }
  if (now - drawAt >= 100) {
    drawAt = now;
    updateClock();
    if (!recovery) weather::loop();
    if (model.timer.update(millis())) ring(model.timer.pomodoro ? (model.timer.resting ? "Take a break" : "Back to focus") : "Time is up");
    rotateFaces();
    draw();
    int b = pending(ringUntil) ? max(brightNow(), 60) : setupMode ? max(brightNow(), 30) : brightNow();
    if (b != brightShown) display::brightness(brightShown = b);
  }
  if (!setupMode && everUp && face == FACE_PHOTOS && !noticeUntil && !ringUntil && !messageUntil) media::show(cfg.photoSec);
  delay(1);
}
