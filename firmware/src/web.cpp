#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <Updater.h>
#include <WiFiUdp.h>
#include "app.h"
#include "media.h"
#include "page.h"

namespace web {
static ESP8266WebServer server(80);
static bool uploadOk;
static String uploadErr;

static void reply(int code, const String &msg = "ok") {
  JsonDocument d; d[code < 300 ? "ok" : "error"] = msg;
  String s; serializeJson(d, s);
  server.send(code, "application/json", s);
}
static void reply(const JsonDocument &d) { String s; serializeJson(d, s); server.send(200, "application/json", s); }

static bool allowed() { return recovery || !cfg.adminPass[0] || server.authenticate("admin", cfg.adminPass); }
// Other websites cannot set a custom header without permission this server never
// gives, so requiring one stops them from driving the cube through your browser.
static bool trusted() { return server.hasHeader("X-OpenCube"); }

static std::function<void()> guard(void (*fn)(), bool change) {
  return [fn, change] {
    if (!allowed()) return server.requestAuthentication(BASIC_AUTH, "OpenCube");
    if (change && !trusted()) return reply(403, "Missing X-OpenCube header");
    fn();
  };
}
static bool body(JsonDocument &d) {
  if (!deserializeJson(d, server.arg("plain"))) return true;
  reply(400, "Invalid JSON");
  return false;
}
static bool okName(const String &n) { return n.length() && n.length() < 32 && n.indexOf('/') < 0 && n[0] != '.' && media::supported(n); }
static String path(const String &n) { return String(media::DIR) + "/" + n; }

static void state() {
  JsonDocument d;
  writeJson(d["config"].to<JsonObject>(), false);
  JsonObject s = d["status"].to<JsonObject>();
  s["version"] = VERSION; s["setup"] = setupMode; s["recovery"] = recovery; s["heap"] = ESP.getFreeHeap(); s["block"] = ESP.getMaxFreeBlockSize(); s["uptime"] = millis() / 1000;
  s["ip"] = WiFi.localIP().toString(); s["rssi"] = WiFi.RSSI(); s["mqtt"] = mqtt::connected();
  s["face"] = FACE_NAMES[faceNow()]; s["bright"] = brightNow(); s["reset"] = ESP.getResetReason();
  char t[20]; snprintf(t, sizeof t, "%04d-%02d-%02d %02d:%02d", model.year, model.mon, model.mday, model.hour, model.min);
  if (model.timeOk) s["time"] = t;
  if (model.wx.ok) { s["temp"] = model.wx.temp / 10.0f; s["weather"] = wmoName(model.wx.code); }
  s["timer"] = int(model.timer.mode); s["left"] = model.timer.left(millis()) / 1000;
  reply(d);
}
static void setConfig() {
  JsonDocument d;
  if (!body(d)) return;
  bool wifi = d["ssid"].is<const char *>();
  applyJson(d.as<JsonObjectConst>());
  if (!saveConfig()) return reply(500, "Could not save to flash");
  configChanged();
  reply(200);
  if (wifi) rebootSoon();
}
static void scan() {
  int n = WiFi.scanComplete();
  JsonDocument d;
  JsonArray a = d["networks"].to<JsonArray>();
  if (n == WIFI_SCAN_FAILED) { WiFi.scanNetworks(true); n = WIFI_SCAN_RUNNING; }
  d["busy"] = n == WIFI_SCAN_RUNNING;
  for (int i = 0; i < n && i < 20; i++) {
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = WiFi.SSID(i); o["rssi"] = WiFi.RSSI(i); o["open"] = WiFi.encryptionType(i) == ENC_TYPE_NONE;
  }
  if (n >= 0) WiFi.scanDelete();
  reply(d);
}
static void files() {
  JsonDocument d;
  FSInfo i; LittleFS.info(i);
  d["free"] = i.totalBytes - i.usedBytes;
  JsonArray a = d["files"].to<JsonArray>();
  Dir dir = LittleFS.openDir(media::DIR);
  while (dir.next() && a.size() < 100) if (dir.isFile()) { JsonObject o = a.add<JsonObject>(); o["name"] = dir.fileName(); o["size"] = dir.fileSize(); }
  reply(d);
}
static void sendImage() {
  String n = server.arg("name");
  File f = okName(n) ? LittleFS.open(path(n), "r") : File();
  if (!f) return reply(404, "No such picture");
  n.toLowerCase();
  server.streamFile(f, n.endsWith(".gif") ? "image/gif" : "image/jpeg");
}
static void removeImage() {
  String n = server.arg("name");
  if (n.indexOf('/') >= 0) return reply(400, "Bad name");
  media::stop();
  LittleFS.remove(path(n)) ? reply(200) : reply(404, "No such picture");
}

static bool uploadAllowed() { return allowed() && trusted(); }

static void onImage() {
  static File out;
  static String name;
  HTTPUpload &u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    uploadOk = false; uploadErr = "Upload refused"; name = "";
    if (!uploadAllowed()) return;
    if (!okName(u.filename)) { uploadErr = "Use a .jpg or .gif name under 32 characters"; return; }
    media::stop();
    LittleFS.mkdir(media::DIR);
    name = u.filename;
    out = LittleFS.open(path(name), "w");
    uploadOk = bool(out); uploadErr = "Could not write the file";
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (uploadOk && out.write(u.buf, u.currentSize) != u.currentSize) { uploadOk = false; uploadErr = "Not enough space"; }
  } else if (name.length()) {
    if (u.status == UPLOAD_FILE_ABORTED) uploadOk = false;
    out.close();
    if (!uploadOk) LittleFS.remove(path(name));
  }
}
static void onFirmware() {
  static bool active;
  HTTPUpload &u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    active = uploadOk = false; uploadErr = "Update refused";
    if (!uploadAllowed()) return;
    media::stop();
    WiFiUDP::stopAll();
    active = Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000);
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (active && Update.write(u.buf, u.currentSize) != u.currentSize) active = false;
  } else if (u.status == UPLOAD_FILE_END) uploadOk = active && Update.end(true);
  else if (active) Update.end();
  if (!uploadOk && Update.hasError()) uploadErr = Update.getErrorString();
  yield();
}
static void uploaded() { uploadOk ? reply(200) : reply(400, uploadErr); }

void begin() {
  server.collectHeaders("X-OpenCube");
  server.on("/", HTTP_GET, guard([] {
    server.sendHeader("Content-Encoding", "gzip");
    server.sendHeader("X-Frame-Options", "DENY");
    server.sendHeader("Cache-Control", "no-cache");
    server.send_P(200, "text/html; charset=utf-8", reinterpret_cast<const char *>(PAGE), sizeof PAGE);
  }, false));
  server.on("/api/state", HTTP_GET, guard(state, false));
  server.on("/api/config", HTTP_POST, guard(setConfig, true));
  server.on("/api/scan", HTTP_GET, guard(scan, false));
  server.on("/api/files", HTTP_GET, guard(files, false));
  server.on("/api/image", HTTP_GET, guard(sendImage, false));
  server.on("/api/image", HTTP_DELETE, guard(removeImage, true));
  server.on("/api/image", HTTP_POST, guard(uploaded, true), onImage);
  server.on("/api/update", HTTP_POST, guard([] { uploaded(); if (uploadOk) rebootSoon(); }, true), onFirmware);
  server.on("/api/show", HTTP_POST, guard([] { JsonDocument d; if (!body(d)) return; media::select(d["name"] | ""); cmdFace("photos"); reply(200); }, true));
  server.on("/api/face", HTTP_POST, guard([] { JsonDocument d; if (body(d)) cmdFace(d["face"]) ? reply(200) : reply(400, "Unknown face"); }, true));
  server.on("/api/brightness", HTTP_POST, guard([] { JsonDocument d; if (!body(d)) return; if (!d["percent"].is<int>()) return reply(400, "percent is required"); cmdBright(d["percent"]); reply(200); }, true));
  server.on("/api/notify", HTTP_POST, guard([] { JsonDocument d; if (body(d)) cmdNotify(d.as<JsonObjectConst>()) ? reply(200) : reply(400, "title or text is required"); }, true));
  server.on("/api/values", HTTP_POST, guard([] { JsonDocument d; if (body(d)) cmdValues(d.as<JsonArrayConst>()) ? reply(200) : reply(400, "Send a list of values"); }, true));
  server.on("/api/timer", HTTP_POST, guard([] { JsonDocument d; if (body(d)) cmdTimer(d.as<JsonObjectConst>()) ? reply(200) : reply(400, "Unknown action"); }, true));
  server.on("/api/reboot", HTTP_POST, guard([] { reply(200); rebootSoon(); }, true));
  server.on("/api/reset", HTTP_POST, guard([] { cfg = Config(); saveConfig() ? reply(200) : reply(500, "Could not save"); rebootSoon(); }, true));
  server.onNotFound([] {
    if (!setupMode) return reply(404, "Not found");
    server.sendHeader("Location", "http://192.168.4.1/");   // captive portal
    server.send(302, "text/plain", "");
  });
  server.begin();
}
void loop() { server.handleClient(); }
}
