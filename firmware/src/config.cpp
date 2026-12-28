#include "config.h"
#include <LittleFS.h>

Config cfg;
static const char FILE_[] = "/cube.json", TMP[] = "/cube.tmp";

uint32_t parseColor(const char *s, uint32_t f) {
  if (!s || *s != '#' || strlen(s) != 7) return f;
  char *end; uint32_t v = strtoul(s + 1, &end, 16);
  return *end ? f : v;
}

template <size_t N> static void str(JsonObjectConst o, const char *k, char (&d)[N]) {
  if (o[k].is<const char *>()) setStr(d, o[k].as<const char *>());
}
template <class T> static void num(JsonObjectConst o, const char *k, T &d, int lo, int hi) {
  if (o[k].is<int>()) d = constrain(o[k].as<int>(), lo, hi);
}
static void flag(JsonObjectConst o, const char *k, bool &d) { if (o[k].is<bool>()) d = o[k]; }
static void col(JsonObjectConst o, const char *k, uint32_t &d) { if (o[k].is<const char *>()) d = parseColor(o[k], d); }

void applyJson(JsonObjectConst o) {
  str(o, "ssid", cfg.ssid); str(o, "wifiPass", cfg.wifiPass);
  str(o, "adminPass", cfg.adminPass); str(o, "mqttPass", cfg.mqttPass);
  if (o["name"].is<const char *>()) {       // must be a valid hostname
    char t[sizeof cfg.name]; size_t n = 0;
    for (const char *p = o["name"]; *p && n < sizeof t - 1; p++)
      if (isalnum(uint8_t(*p)) || (*p == '-' && n)) t[n++] = tolower(uint8_t(*p));
    while (n && t[n - 1] == '-') n--;
    t[n] = 0;
    if (n) setStr(cfg.name, t);
  }
  str(o, "city", cfg.city);
  if (o["lat"].is<float>() && o["lon"].is<float>()) {
    float a = o["lat"], b = o["lon"];
    if (fabsf(a) <= 90 && fabsf(b) <= 180) { cfg.lat = a; cfg.lon = b; cfg.hasPlace = true; }
  }
  flag(o, "tzAuto", cfg.tzAuto); num(o, "tzMin", cfg.tzMin, -720, 840); num(o, "lastTz", cfg.lastTz, -720, 840);
  str(o, "ntp", cfg.ntp);
  if (!cfg.ntp[0]) setStr(cfg.ntp, "pool.ntp.org");
  flag(o, "h12", cfg.h12); flag(o, "fahrenheit", cfg.fahrenheit); flag(o, "blink", cfg.blink);
  num(o, "dateFmt", cfg.dateFmt, 0, 2);
  col(o, "color", cfg.color); col(o, "accent", cfg.accent);
  num(o, "bright", cfg.bright, 1, 100);
  flag(o, "night", cfg.night); num(o, "nightFrom", cfg.nightFrom, 0, 1439); num(o, "nightTo", cfg.nightTo, 0, 1439);
  num(o, "nightBright", cfg.nightBright, 0, 100);
  int f = faceByName(o["face"]);
  if (f >= 0) cfg.face = f;
  if (o["faces"].is<JsonArrayConst>()) {
    uint8_t m = 0;
    for (JsonVariantConst v : o["faces"].as<JsonArrayConst>()) if ((f = faceByName(v)) >= 0) m |= 1 << f;
    cfg.faces = m;
  }
  num(o, "rotate", cfg.rotate, 0, 3600);
  if (cfg.rotate && cfg.rotate < 5) cfg.rotate = 5;
  num(o, "photoSec", cfg.photoSec, 2, 3600);
  num(o, "work", cfg.work, 1, 180); num(o, "rest", cfg.rest, 1, 60);
  flag(o, "mirror", cfg.mirror); flag(o, "flip", cfg.flip);
  if (o["alarms"].is<JsonArrayConst>()) {
    int i = 0;
    for (JsonObjectConst a : o["alarms"].as<JsonArrayConst>()) {
      if (i >= 3) break;
      Alarm &d = cfg.alarms[i++];
      flag(a, "on", d.on); num(a, "at", d.at, 0, 1439); num(a, "days", d.days, 0, 127); str(a, "label", d.label);
    }
  }
  str(o, "mqttHost", cfg.mqttHost); str(o, "mqttUser", cfg.mqttUser); num(o, "mqttPort", cfg.mqttPort, 1, 65535);
}

static String hex(uint32_t c) { char b[8]; snprintf(b, sizeof b, "#%06x", unsigned(c & 0xFFFFFF)); return b; }

void writeJson(JsonObject o, bool secrets) {
  o["ssid"] = cfg.ssid;
  if (secrets) { o["wifiPass"] = cfg.wifiPass; o["adminPass"] = cfg.adminPass; o["mqttPass"] = cfg.mqttPass; o["lastTz"] = cfg.lastTz; }
  else { o["hasAdminPass"] = cfg.adminPass[0] != 0; o["hasMqttPass"] = cfg.mqttPass[0] != 0; o["hasPlace"] = cfg.hasPlace; }
  o["name"] = cfg.name; o["city"] = cfg.city;
  if (cfg.hasPlace) { o["lat"] = cfg.lat; o["lon"] = cfg.lon; }
  o["tzAuto"] = cfg.tzAuto; o["tzMin"] = cfg.tzMin; o["ntp"] = cfg.ntp;
  o["h12"] = cfg.h12; o["fahrenheit"] = cfg.fahrenheit; o["blink"] = cfg.blink; o["dateFmt"] = cfg.dateFmt;
  o["color"] = hex(cfg.color); o["accent"] = hex(cfg.accent);
  o["bright"] = cfg.bright; o["night"] = cfg.night; o["nightFrom"] = cfg.nightFrom; o["nightTo"] = cfg.nightTo; o["nightBright"] = cfg.nightBright;
  o["face"] = FACE_NAMES[cfg.face];
  JsonArray f = o["faces"].to<JsonArray>();
  for (int i = 0; i < FACE_COUNT; i++) if (cfg.faces >> i & 1) f.add(FACE_NAMES[i]);
  o["rotate"] = cfg.rotate; o["photoSec"] = cfg.photoSec; o["work"] = cfg.work; o["rest"] = cfg.rest;
  o["mirror"] = cfg.mirror; o["flip"] = cfg.flip;
  JsonArray al = o["alarms"].to<JsonArray>();
  for (auto &a : cfg.alarms) { JsonObject x = al.add<JsonObject>(); x["on"] = a.on; x["at"] = a.at; x["days"] = a.days; x["label"] = a.label; }
  o["mqttHost"] = cfg.mqttHost; o["mqttUser"] = cfg.mqttUser; o["mqttPort"] = cfg.mqttPort;
}

bool saveConfig() {
  JsonDocument d;
  writeJson(d.to<JsonObject>(), true);
  File f = LittleFS.open(TMP, "w");
  if (!f || d.overflowed()) return false;
  size_t n = serializeJson(d, f);
  f.close();
  return n == measureJson(d) && LittleFS.rename(TMP, FILE_);  // atomic replace
}

void loadConfig() {
  JsonDocument d;
  File f = LittleFS.open(FILE_, "r");
  if (f) {
    if (!deserializeJson(d, f)) applyJson(d.as<JsonObjectConst>());
    return;
  }
  // First run: adopt the WiFi network the factory firmware saved, so no new setup is needed.
  f = LittleFS.open("/config.json", "r");
  if (f && !deserializeJson(d, f)) { setStr(cfg.ssid, d["a"] | ""); setStr(cfg.wifiPass, d["p"] | ""); }
}
