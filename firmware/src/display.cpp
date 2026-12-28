// ST7789 240x240 panel. Pins, SPI mode and register values were read out of the
// factory firmware (V7.1.24) by disassembly; see README "Hardware".
#include "display.h"
#include <SPI.h>

namespace display {
static constexpr uint8_t DC = 0, RST = 2, BL = 5, CS = 15;
static constexpr int BAND = 10;        // rows per pass: 4.8 KB of RAM
static uint32_t band[SCREEN * BAND / 2];       // 32-bit for SPI alignment
static uint32_t hashes[SCREEN / BAND];
static int rowOffset = 0;

static void cmd(uint8_t c, std::initializer_list<uint8_t> args = {}) {
  digitalWrite(DC, LOW); SPI.write(c); digitalWrite(DC, HIGH);
  for (uint8_t a : args) SPI.write(a);
}
static void window(int x, int y, int w, int h) {
  int x2 = x + w - 1; y += rowOffset; int y2 = y + h - 1;
  cmd(0x2A, {uint8_t(x >> 8), uint8_t(x), uint8_t(x2 >> 8), uint8_t(x2)});
  cmd(0x2B, {uint8_t(y >> 8), uint8_t(y), uint8_t(y2 >> 8), uint8_t(y2)});
  cmd(0x2C);
}

void brightness(uint8_t p) {                   // the backlight is active-low
  if (p > 100) p = 100;
  int duty = p ? 4 + p * p * 251 / 10000 : 0;  // squared, so the slider looks even
  analogWrite(BL, 255 - duty);
}

void orient(bool mirror, bool flip) {
  cmd(0x36, {uint8_t((mirror ? 0x40 : 0) ^ (flip ? 0xC0 : 0))});
  rowOffset = flip ? 80 : 0;                   // 240 visible rows of the controller's 320
  memset(hashes, 0, sizeof hashes);
}

void begin() {
  analogWriteRange(255); analogWriteFreq(1000);
  pinMode(BL, OUTPUT); digitalWrite(BL, HIGH); // dark until something is drawn
  pinMode(CS, OUTPUT); digitalWrite(CS, LOW);
  pinMode(DC, OUTPUT); digitalWrite(DC, HIGH);
  SPI.begin();
  SPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE3));
  pinMode(RST, OUTPUT);
  digitalWrite(RST, HIGH); delay(5); digitalWrite(RST, LOW); delay(20); digitalWrite(RST, HIGH); delay(150);
  cmd(0x11); delay(120);
  cmd(0xB2, {0x1F, 0x1F, 0x00, 0x33, 0x33});
  cmd(0x35, {0x00}); cmd(0x36, {0x40}); cmd(0x3A, {0x05});
  cmd(0xB7, {0x00}); cmd(0xBB, {0x36}); cmd(0xC0, {0x2C}); cmd(0xC2, {0x01}); cmd(0xC3, {0x13});
  cmd(0xC4, {0x20}); cmd(0xC6, {0x13}); cmd(0xD6, {0xA1}); cmd(0xD0, {0xA4, 0xA1}); cmd(0xD6, {0xA1});
  cmd(0xE0, {0xF0, 0x08, 0x0E, 0x09, 0x08, 0x04, 0x2F, 0x33, 0x45, 0x36, 0x13, 0x12, 0x2A, 0x2D});
  cmd(0xE1, {0xF0, 0x0E, 0x12, 0x0C, 0x0A, 0x15, 0x2E, 0x32, 0x44, 0x39, 0x17, 0x18, 0x2B, 0x2F});
  cmd(0xE4, {0x1D, 0x00, 0x00});
  cmd(0x21); black(); cmd(0x29);
}

void render(const std::function<void(Canvas &)> &draw) {
  uint16_t *px = reinterpret_cast<uint16_t *>(band);
  for (int i = 0; i < SCREEN / BAND; i++) {
    Canvas c(px, i * BAND, BAND);
    draw(c);
    uint32_t h = 2166136261u;
    for (uint32_t &w : band) {
      h = (h ^ w) * 16777619u; h ^= h >> 15;
      w = (w & 0x00FF00FF) << 8 | (w >> 8 & 0x00FF00FF);  // panel wants big-endian
    }
    if (!h) h = 1;                             // 0 means "unknown"
    if (h != hashes[i]) {
      hashes[i] = h;
      window(0, i * BAND, SCREEN, BAND);
      SPI.writeBytes(reinterpret_cast<uint8_t *>(band), sizeof band);
    }
    yield();
  }
}

void push(int x, int y, int w, int h, uint16_t *p) {
  int sx = x < 0 ? -x : 0, n = min(w, SCREEN - x) - sx;
  if (n <= 0) return;
  for (int i = max(0, y) / BAND; i <= min(SCREEN - 1, y + h - 1) / BAND; i++) hashes[i] = 0;
  int y1 = max(0, -y), y2 = min(h, SCREEN - y);
  if (y2 <= y1) return;
  window(x + sx, y + y1, n, y2 - y1);
  if (n == w) { SPI.writeBytes(reinterpret_cast<uint8_t *>(p + y1 * w), n * 2 * (y2 - y1)); return; }
  for (int j = y1; j < y2; j++) SPI.writeBytes(reinterpret_cast<uint8_t *>(p + j * w + sx), n * 2);
}

void black() {
  memset(band, 0, sizeof band); memset(hashes, 0, sizeof hashes);
  window(0, 0, SCREEN, SCREEN);
  for (int i = 0; i < SCREEN / BAND; i++) SPI.writeBytes(reinterpret_cast<uint8_t *>(band), sizeof band);
}
}
