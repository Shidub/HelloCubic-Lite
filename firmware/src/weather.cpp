// Forecast and air quality from open-meteo.com: free, and no API key to leak or run out.
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include "app.h"
#include "media.h"

#ifndef FORECAST_API                    // the emulator points these at a fake service
#define FORECAST_API "http://api.open-meteo.com"
#define AIR_API "http://air-quality-api.open-meteo.com"
#endif

namespace weather {
static uint32_t nextAt = 0, okAt = 0;
static bool aqiNext = false;

static bool get(const String &url, JsonDocument &filter, JsonDocument &out) {
  media::makeRoom();
  WiFiClient c;
  HTTPClient h;
  h.useHTTP10(true);                  // no chunked encoding, so the body can be parsed as it streams
  h.setTimeout(5000);
  if (!h.begin(c, url)) return false;
  bool ok = h.GET() == 200 && !deserializeJson(out, h.getStream(), DeserializationOption::Filter(filter));
  h.end();
  return ok;
}
static String place() { return "latitude=" + String(cfg.lat, 4) + "&longitude=" + String(cfg.lon, 4); }
static int tenths(JsonVariantConst v) { return lroundf(v.as<float>() * 10); }

static bool forecast() {
  JsonDocument f, d;
  f["utc_offset_seconds"] = true; f["current"] = true; f["daily"] = true;
  if (!get(FORECAST_API "/v1/forecast?" + place() +
      "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
      "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
      "&timezone=auto&timeformat=unixtime&forecast_days=4", f, d)) return false;
  JsonObjectConst c = d["current"], y = d["daily"];
  if (!c["temperature_2m"].is<float>() || y["temperature_2m_max"].size() < 4) return false;
  Weather &w = model.wx;
  int tz = (d["utc_offset_seconds"] | 0) / 60;
  w.temp = tenths(c["temperature_2m"]); w.feels = tenths(c["apparent_temperature"]);
  w.hum = c["relative_humidity_2m"]; w.code = c["weather_code"]; w.wind = tenths(c["wind_speed_10m"]);
  w.day = (c["is_day"] | 1) != 0;
  for (int i = 0; i < 4; i++) {
    w.days[i].code = y["weather_code"][i]; w.days[i].rain = y["precipitation_probability_max"][i] | 0;
    w.days[i].hi = tenths(y["temperature_2m_max"][i]); w.days[i].lo = tenths(y["temperature_2m_min"][i]);
  }
  auto local = [&](JsonVariantConst v) -> int {
    int64_t t = v | int64_t(0);
    return t > 0 ? int((t + tz * 60) % 86400 / 60) : -1;
  };
  w.rise = local(y["sunrise"][0]); w.set = local(y["sunset"][0]);
  w.ok = true;
  if (cfg.lastTz != tz) { cfg.lastTz = tz; saveConfig(); }   // only on travel or a DST change
  return true;
}
static void air() {
  JsonDocument f, d;
  f["current"]["us_aqi"] = true;
  bool ok = get(AIR_API "/v1/air-quality?" + place() + "&current=us_aqi", f, d);
  model.wx.aqi = ok ? int(d["current"]["us_aqi"] | -1) : -1;
}

void refresh() { nextAt = 0; aqiNext = false; model.wx = Weather(); }

void loop() {
  uint32_t now = millis();
  if (!cfg.hasPlace || WiFi.status() != WL_CONNECTED || (nextAt && int32_t(now - nextAt) < 0)) return;
  if (aqiNext) { air(); aqiNext = false; nextAt = (millis() + 20 * 60000UL) | 1; return; }
  bool ok = forecast();
  now = millis();
  if (ok) { okAt = now; aqiNext = true; nextAt = (now + 2000) | 1; }
  else {
    nextAt = (now + 60000) | 1;
    if (model.wx.ok && now - okAt > 3 * 3600000UL) model.wx.ok = false;  // do not show stale weather
  }
}
}
