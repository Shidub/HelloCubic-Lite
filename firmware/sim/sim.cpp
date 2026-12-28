// Runs the real drawing and timer code on a PC: checks the logic, writes screenshots as PPM.
#include <cassert>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "../src/faces.h"

static std::string dir;
static void shot(const char *name, std::function<void(Canvas &)> draw) {
  constexpr int BAND = 20;
  std::vector<uint16_t> all(240 * 240), one(240 * 240);
  for (int y = 0; y < 240; y += BAND) {
    std::vector<uint16_t> b(240 * BAND + 2, 0xBEEF);
    Canvas c(b.data() + 1, y, BAND);
    draw(c);
    assert(b.front() == 0xBEEF && b.back() == 0xBEEF);  // nothing drew outside its band
    std::copy(b.begin() + 1, b.end() - 1, all.begin() + y * 240);
  }
  Canvas c(one.data(), 0, 240);
  draw(c);
  assert(all == one);  // band-by-band output is identical to a full frame
  FILE *f = fopen((dir + "/" + name + ".ppm").c_str(), "wb");
  fprintf(f, "P6 240 240 255\n");
  for (uint16_t p : all) { fputc((p >> 11) * 255 / 31, f); fputc((p >> 5 & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); }
  fclose(f);
}

int main(int argc, char **argv) {
  dir = argc > 1 ? argv[1] : ".";
  // Timer logic, including the 49-day millis() rollover
  Timer t;
  uint32_t now = 0xFFFFF000;
  t.start(10, now);
  assert(!t.update(now + 9999) && t.left(now + 4000) == 6000);
  t.pause(now + 4000); assert(t.left(now + 99999) == 6000);
  t.resume(now + 50000); assert(!t.update(now + 55999) && t.update(now + 56000) && t.mode == Timer::DONE && !t.update(now + 60000));
  t.startPomodoro(0);
  assert(t.update(25 * 60000) && t.resting && t.rounds == 1 && t.update(30 * 60000) && !t.resting && t.mode == Timer::RUN);
  assert(inWindow(23 * 60, 1320, 420) && inWindow(60, 1320, 420) && !inWindow(720, 1320, 420) && !inWindow(5, 5, 5) && inWindow(5, 5, 6));
  // Published dates: full moon 2026-01-03 10:03 UTC, new moon 2026-01-18 19:52 UTC
  assert(abs(moonPhase(1767434580) - 500) < 25);
  { int p = moonPhase(1768765920); assert(p < 25 || p > 975); }
  assert(faceByName("sky") == FACE_SKY && faceByName("x") < 0 && faceByName(nullptr) < 0);

  Model m;
  m.timeOk = true; m.year = 2026; m.mon = 12; m.mday = 28; m.wday = 1; m.hour = 15; m.min = 35; m.sec = 24;
  m.epoch = 1798472124; m.ms = 1000; m.color = rgb(0xFFFFFF); m.accent = rgb(0xFF9F1C);
  strcpy(m.city, "Reykjavík");
  m.wx.ok = true; m.wx.temp = 274; m.wx.code = 2; m.wx.rise = 495; m.wx.set = 960; m.wx.aqi = 42;
  uint8_t codes[] = {2, 63, 73, 95}; int16_t hi[] = {291, 224, -12, 105}, lo[] = {182, 151, -104, 31}; uint8_t rain[] = {10, 80, 55, 90};
  for (int i = 0; i < 4; i++) m.wx.days[i] = {codes[i], rain[i], hi[i], lo[i]};
  for (int f = 0; f < FACE_COUNT; f++) shot(FACE_NAMES[f], [&](Canvas &c) { drawFace(c, m, FaceId(f)); });
  uint8_t all[] = {0, 3, 45, 61, 75, 95};
  for (uint8_t code : all) { m.wx.code = code; m.wx.day = code != 0; m.h12 = code == 0; m.fahrenheit = code == 75; m.wx.temp = code == 75 ? -274 : 184;
    shot(("weather" + std::to_string(code)).c_str(), [&](Canvas &c) { drawFace(c, m, FACE_WEATHER); }); }
  m.h12 = false; m.fahrenheit = false;
  m.timer.startPomodoro(0); m.ms = 400000;
  shot("timer_focus", [&](Canvas &c) { drawFace(c, m, FACE_TIMER); });
  for (uint32_t ms : {1u, 500000u, 749000u, 751000u, 1100000u, 1499000u}) { m.ms = ms; shot(("ring" + std::to_string(ms)).c_str(), [&](Canvas &c) { drawFace(c, m, FACE_TIMER); }); }
  m.timer.start(7500, 0); m.ms = 1000;
  shot("timer_long", [&](Canvas &c) { drawFace(c, m, FACE_TIMER); });
  auto slot = [&](int i, const char *l, const char *v, const char *u, uint32_t col) { strcpy(m.slots[i].label, l); strcpy(m.slots[i].value, v); strcpy(m.slots[i].unit, u); m.slots[i].color = rgb(col); };
  slot(0, "Living room", "21.4", "°C", 0xFF9F1C); shot("values1", [&](Canvas &c) { drawFace(c, m, FACE_VALUES); });
  slot(1, "Solar", "3.2", "kW", 0x3DDC84); shot("values2", [&](Canvas &c) { drawFace(c, m, FACE_VALUES); });
  slot(2, "Front door is a", "Closed", "", 0xFFFFFF); slot(3, "BTC", "1234567.8901", "USD", 0x3FA9F5); shot("values4", [&](Canvas &c) { drawFace(c, m, FACE_VALUES); });
  Notice n; strcpy(n.title, "Washing machine"); strcpy(n.text, "The cycle has finished. Don’t forget to hang everything up before it creases: Åsa’s shirts too! Unbreakable: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"); n.color = rgb(0x3FA9F5);
  shot("notice", [&](Canvas &c) { drawNotice(c, m, n); });
  strcpy(n.title, "Łódź"); strcpy(n.text, "Zażółć gęślą jaźń"); shot("polish", [&](Canvas &c) { drawNotice(c, m, n); });
  shot("alarm", [&](Canvas &c) { drawRing(c, m, "Wake up"); });
  shot("setup", [&](Canvas &c) { drawSetup(c, "OpenCube-1A2B", "cube1A2B", "192.168.4.1"); });
  shot("message", [&](Canvas &c) { drawMessage(c, "Connecting", "My home WiFi network", uint16_t(0xFFFF)); });
  strcpy(n.title, "\xC3"); strcpy(n.text, "bad \xFF utf8 \xE2\x82"); shot("badutf8", [&](Canvas &c) { drawNotice(c, m, n); });
  puts("all checks passed");
}
