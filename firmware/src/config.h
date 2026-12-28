#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "model.h"

struct Alarm { bool on = false; uint16_t at = 420; uint8_t days = 0x3E; char label[24] = "Wake up"; };  // days: bit 0 = Sunday

struct Config {
  // Secrets: never sent back to a browser.
  char ssid[33] = "", wifiPass[65] = "", adminPass[33] = "", mqttPass[65] = "";

  char name[25] = "opencube";              // hostname and MQTT topic
  char city[32] = "";
  float lat = 0, lon = 0;
  bool hasPlace = false;
  bool tzAuto = true;
  int16_t tzMin = 0, lastTz = 0;           // manual offset; last offset learnt from the weather service
  char ntp[48] = "pool.ntp.org";
  bool h12 = false, fahrenheit = false, blink = true;
  uint8_t dateFmt = 0;
  uint32_t color = 0xFFFFFF, accent = 0xFF9F1C;
  uint8_t bright = 80;                     // percent
  bool night = false;
  uint16_t nightFrom = 1320, nightTo = 420;
  uint8_t nightBright = 15;
  uint8_t face = FACE_WEATHER, faces = (1 << FACE_WEATHER) | (1 << FACE_FORECAST) | (1 << FACE_SKY);
  uint16_t rotate = 0, photoSec = 10;      // seconds; rotate 0 = stay on one face
  uint16_t work = 25, rest = 5;
  bool mirror = true, flip = false;        // mirror suits the glass prism
  Alarm alarms[3];
  char mqttHost[64] = "", mqttUser[33] = "";
  uint16_t mqttPort = 1883;
};
extern Config cfg;

void loadConfig();
bool saveConfig();
void applyJson(JsonObjectConst o);         // every field optional and range-checked; includes secrets
void writeJson(JsonObject o, bool secrets);
template <size_t N> void setStr(char (&d)[N], const char *s) {
  size_t n = s ? strlen(s) : 0;
  if (n >= N) { n = N - 1; while (n && (s[n] & 0xC0) == 0x80) n--; }
  memcpy(d, s ? s : "", n);
  d[n] = 0;
}
uint32_t parseColor(const char *s, uint32_t fallback);
