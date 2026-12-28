// Everything the faces need to draw themselves. No Arduino dependencies.
#pragma once
#include <stdint.h>
#include <string.h>

enum FaceId : uint8_t { FACE_WEATHER, FACE_CLOCK, FACE_FORECAST, FACE_SKY, FACE_TIMER, FACE_VALUES, FACE_PHOTOS, FACE_COUNT };
extern const char *const FACE_NAMES[FACE_COUNT];
int faceByName(const char *n);  // -1 when unknown

struct Day { uint8_t code = 0; uint8_t rain = 0; int16_t hi = 0, lo = 0; };  // temperatures in 0.1 C

struct Weather {
  bool ok = false, day = true;
  int16_t temp = 0, feels = 0;
  uint8_t hum = 0, code = 0;
  uint16_t wind = 0;                 // 0.1 km/h
  int16_t rise = -1, set = -1;       // local minutes, -1 = none today
  int16_t aqi = -1;                  // US AQI
  Day days[4];
};

struct Slot { char label[16] = "", value[14] = "", unit[8] = ""; uint16_t color = 0xFFFF; };

struct Notice { char title[32] = "", text[160] = ""; uint16_t color = 0xFFFF; };

// Countdown and Pomodoro. All times come in as milliseconds and may wrap.
struct Timer {
  enum Mode : uint8_t { IDLE, RUN, PAUSED, DONE };
  Mode mode = IDLE;
  bool pomodoro = false, resting = false;
  uint16_t workMin = 25, breakMin = 5, rounds = 0;
  uint32_t total = 0;                // ms
  void start(uint32_t seconds, uint32_t now);
  void startPomodoro(uint32_t now);
  void pause(uint32_t now);
  void resume(uint32_t now);
  void reset() { mode = IDLE; pomodoro = resting = false; rounds = 0; total = 0; }
  bool update(uint32_t now);         // true once, when a period ends
  uint32_t left(uint32_t now) const; // ms
 private:
  uint32_t mark = 0, remain = 0;     // `remain` ms were left at time `mark`
  void begin(uint32_t ms, uint32_t now) { total = remain = ms; mark = now; mode = RUN; }
};

struct Model {
  bool timeOk = false, h12 = false, fahrenheit = false, mph = false, blink = true;
  uint8_t dateFmt = 0;               // 0 "Mon 5 Jan", 1 "Mon Jan 5", 2 "2026-01-05"
  int year = 2026, mon = 1, mday = 1, wday = 0, hour = 0, min = 0, sec = 0;
  uint32_t epoch = 0;                // UTC
  uint32_t ms = 0;                   // for animation
  uint16_t color = 0xFFFF, accent = 0xFFFF;
  char city[32] = "";
  Weather wx;
  Slot slots[4];
  Timer timer;
};

int moonPhase(uint32_t epoch);            // 0..999, 0 = new, 500 = full
const char *moonName(int phase);
const char *wmoName(uint8_t code);
bool inWindow(int now, int from, int to); // minutes of day; the window may cross midnight
