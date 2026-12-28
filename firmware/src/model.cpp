#include "model.h"

const char *const FACE_NAMES[FACE_COUNT] = {"weather", "clock", "forecast", "sky", "timer", "values", "photos"};

int faceByName(const char *n) {
  for (int i = 0; n && i < FACE_COUNT; i++) if (!strcmp(n, FACE_NAMES[i])) return i;
  return -1;
}

void Timer::start(uint32_t s, uint32_t now) {
  if (s < 1) s = 1;
  if (s > 86400) s = 86400;
  pomodoro = resting = false; rounds = 0;
  begin(s * 1000, now);
}
void Timer::startPomodoro(uint32_t now) {
  pomodoro = true; resting = false; rounds = 0;
  begin(workMin * 60000UL, now);
}
uint32_t Timer::left(uint32_t now) const {
  if (mode == PAUSED) return remain;
  if (mode != RUN) return 0;
  uint32_t gone = now - mark;
  return gone >= remain ? 0 : remain - gone;
}
void Timer::pause(uint32_t now) { if (mode == RUN) { remain = left(now); mode = PAUSED; } }
void Timer::resume(uint32_t now) { if (mode == PAUSED) { mark = now; mode = RUN; } }
bool Timer::update(uint32_t now) {
  if (mode != RUN || left(now)) return false;
  if (pomodoro) {
    if (!resting) rounds++;
    resting = !resting;
    begin((resting ? breakMin : workMin) * 60000UL, now);
  } else mode = DONE;
  return true;
}

int moonPhase(uint32_t e) {
  constexpr uint32_t NEW_MOON = 947182440, MONTH = 2551443;  // 2000-01-06 18:14 UTC, synodic month in s
  return e < NEW_MOON ? 0 : uint64_t((e - NEW_MOON) % MONTH) * 1000 / MONTH;
}
const char *moonName(int p) {
  static const char *const N[] = {"New moon", "Waxing crescent", "First quarter", "Waxing gibbous",
                                  "Full moon", "Waning gibbous", "Last quarter", "Waning crescent"};
  return N[(p + 62) % 1000 / 125];
}
const char *wmoName(uint8_t c) {
  if (c == 0) return "Clear";
  if (c == 1) return "Mostly clear";
  if (c == 2) return "Partly cloudy";
  if (c == 3) return "Overcast";
  if (c <= 48) return "Fog";
  if (c <= 57) return "Drizzle";
  if (c == 66 || c == 67) return "Freezing rain";
  if (c <= 65) return "Rain";
  if (c <= 77) return "Snow";
  if (c <= 82) return "Showers";
  if (c <= 86) return "Snow showers";
  return "Storm";
}
bool inWindow(int n, int a, int b) { return a == b ? false : a < b ? n >= a && n < b : n >= a || n < b; }
