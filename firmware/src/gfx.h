// Small anti-aliased drawing kit. No Arduino dependencies, so sim/ can run it on a PC.
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef ARDUINO
#include <pgmspace.h>
#else
#include <string.h>
#define PROGMEM
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define memcpy_P memcpy
#endif

constexpr int SCREEN = 240;

struct Glyph { uint32_t off; uint16_t cp; uint8_t w, h; int16_t x, y; uint8_t adv; };
struct Font { const uint8_t *data; const Glyph *glyphs; uint16_t count; uint8_t bits; int16_t cap, line; };
extern const Font FS, FM, FL, FXL, FXXL;

constexpr uint16_t rgb(uint32_t c) {
  return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F);
}

enum Align { LEFT, CENTER, RIGHT };

// A window onto rows [y0, y0+h) of the screen. The whole scene is drawn once per
// band and clipped, which avoids needing a 115 KB framebuffer.
class Canvas {
 public:
  uint16_t *buf; int y0, h;
  Canvas(uint16_t *b, int y, int height) : buf(b), y0(y), h(height) {}
  void clear(uint16_t c);
  void blend(int x, int y, uint16_t c, uint8_t a);  // a: 0..16
  void rect(int x, int y, int w, int hh, uint16_t c);
  void round(int x, int y, int w, int hh, int r, uint16_t c);
  void circle(int cx, int cy, int r, uint16_t c);
  void line(int x1, int y1, int x2, int y2, int thick, uint16_t c);
  // Clockwise from 12 o'clock; permille 0..1000 of a full turn.
  void ring(int cx, int cy, int r, int thick, int permille, uint16_t c);
  void moon(int cx, int cy, int r, int phase, uint16_t lit, uint16_t dark);  // phase 0..999, 0 = new
  // y is the baseline. Returns the x after the last glyph.
  int text(const Font &f, int x, int y, const char *s, uint16_t c, Align a = LEFT);
  // Like text(), but shortened with an ellipsis to fit maxw.
  void fit(const Font &f, int x, int y, int maxw, const char *s, uint16_t c, Align a = LEFT);
  // Word-wrapped, centred, at most `lines` lines.
  void wrap(const Font &f, int cx, int y, int maxw, int lines, const char *s, uint16_t c);
 private:
  bool off(int top, int bottom) const { return bottom <= y0 || top >= y0 + h; }
};

bool covers(const Font &f, const char *s);  // does the font have every character?
int textWidth(const Font &f, const char *s, size_t bytes = SIZE_MAX);
