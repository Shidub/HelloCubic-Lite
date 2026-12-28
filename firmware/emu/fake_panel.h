// Stand-in for the SPI library in the PC emulator: decodes what display.cpp sends the
// way an ST7789 would and writes the picture to the PPM file named by $OPENCUBE_SCREEN.
#pragma once
#include <Arduino.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>
#define SPI_MODE3 0x11
struct SPISettings { SPISettings(uint32_t, uint8_t, uint8_t) {} };

struct FakePanel {
  uint16_t gram[320][240] = {};
  bool dc = true;
  uint8_t cmd = 0, madctl = 0, hi = 0;
  std::vector<uint8_t> args;
  int x0 = 0, x1 = 239, y0 = 0, y1 = 319, x = 0, y = 0;
  bool half = false;
  std::atomic<bool> dirty{false};
  void begin() {
    if (getenv("OPENCUBE_SCREEN")) std::thread([this] { for (;; usleep(100000)) flush(); }).detach();
  }
  void beginTransaction(SPISettings) {}
  void write(uint8_t b) {
    if (!dc) { cmd = b; args.clear(); half = false; if (b == 0x2C) { x = x0; y = y0; } return; }
    if (cmd == 0x2C) {
      if (!half) { hi = b; half = true; return; }
      half = false;
      if (x < 0 || x > 239 || y < 0 || y > 319) { fprintf(stderr, "panel: pixel outside memory %d,%d\n", x, y); abort(); }
      gram[y][x] = hi << 8 | b;
      if (++x > x1) { x = x0; if (++y > y1) y = y0; }
      dirty = true;
      return;
    }
    args.push_back(b);
    if (cmd == 0x36) madctl = b;
    if (args.size() == 4) {
      int a = args[0] << 8 | args[1], z = args[2] << 8 | args[3];
      if (cmd == 0x2A) { x0 = a; x1 = z; } else if (cmd == 0x2B) { y0 = a; y1 = z; }
    }
  }
  void writeBytes(uint8_t *p, uint32_t n) { while (n--) write(*p++); }
  void flush() {                               // what someone looking at the cube's prism sees
    const char *f = getenv("OPENCUBE_SCREEN");
    if (!dirty) return;
    dirty = false;
    std::string t = std::string(f) + ".tmp";
    FILE *o = fopen(t.c_str(), "wb");
    if (!o) return;
    fprintf(o, "P6 240 240 255\n");
    bool flip = madctl & 0x80;
    for (int j = 0; j < 240; j++) for (int i = 0; i < 240; i++) {
      uint16_t p = gram[j + (flip ? 80 : 0)][i];
      fputc((p >> 11) * 255 / 31, o); fputc((p >> 5 & 63) * 255 / 63, o); fputc((p & 31) * 255 / 31, o);
    }
    fclose(o); rename(t.c_str(), f);
  }
};
inline FakePanel fakePanel;
#define SPI fakePanel
inline void fakeDigitalWrite(uint8_t pin, uint8_t v) { if (pin == 0) fakePanel.dc = v; }
#define digitalWrite fakeDigitalWrite
inline void fakeAnalogWrite(uint8_t, int v) { fprintf(stderr, "backlight %d\n", v); }
#define analogWrite fakeAnalogWrite
#define analogWriteFreq(hz)
#define analogWriteRange(top)
