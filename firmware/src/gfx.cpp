#include "gfx.h"
#include <math.h>
#include <string.h>
#include "fonts.h"

static uint16_t nextCp(const char *&s) {
  uint8_t c = *s++;
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (!n) return '?';
  uint32_t v = c & (0x3F >> n);
  while (n--) {
    if ((*s & 0xC0) != 0x80) return '?';  // also stops at the terminator
    v = v << 6 | (*s++ & 0x3F);
  }
  return v > 0xFFFF ? '?' : v;
}

static bool find(const Font &f, uint16_t cp, Glyph &g) {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    memcpy_P(&g, &f.glyphs[m], sizeof g);
    if (g.cp == cp) return true;
    if (g.cp < cp) lo = m + 1; else hi = m - 1;
  }
  return cp != '?' && find(f, '?', g);
}

bool covers(const Font &f, const char *s) {
  Glyph g;
  while (*s) { uint16_t cp = nextCp(s); if (!find(f, cp, g) || g.cp != cp) return false; }
  return true;
}

int textWidth(const Font &f, const char *s, size_t bytes) {
  int w = 0; Glyph g;
  const char *start = s;
  while (*s && size_t(s - start) < bytes) if (find(f, nextCp(s), g)) w += g.adv;
  return w;
}

void Canvas::clear(uint16_t c) { for (int i = 0; i < SCREEN * h; i++) buf[i] = c; }

void Canvas::blend(int x, int y, uint16_t c, uint8_t a) {
  if (x < 0 || x >= SCREEN || y < y0 || y >= y0 + h || !a) return;
  uint16_t &d = buf[(y - y0) * SCREEN + x];
  if (a >= 16) { d = c; return; }
  uint32_t D = (d | uint32_t(d) << 16) & 0x07E0F81F, S = (c | uint32_t(c) << 16) & 0x07E0F81F;
  D = (D * (16 - a) + S * a) >> 4 & 0x07E0F81F;
  d = D | D >> 16;
}

void Canvas::rect(int x, int y, int w, int hh, uint16_t c) {
  int x2 = x + w > SCREEN ? SCREEN : x + w, y2 = y + hh > y0 + h ? y0 + h : y + hh;
  if (x < 0) x = 0;
  if (y < y0) y = y0;
  for (; y < y2; y++) for (int i = x; i < x2; i++) buf[(y - y0) * SCREEN + i] = c;
}

// Coverage (0..16) of a pixel at squared distance d2 from the centre of a disc of radius r.
static inline int disc(int d2, int r) {
  if (d2 <= (r - 1) * (r - 1)) return 16;
  if (d2 >= (r + 1) * (r + 1)) return 0;
  int a = int((r + 0.5f - sqrtf(float(d2))) * 16);
  return a < 0 ? 0 : a > 16 ? 16 : a;
}

void Canvas::circle(int cx, int cy, int r, uint16_t c) {
  for (int y = cy - r < y0 ? y0 : cy - r; y <= cy + r && y < y0 + h; y++)
    for (int x = cx - r; x <= cx + r; x++)
      blend(x, y, c, disc((x - cx) * (x - cx) + (y - cy) * (y - cy), r));
}

void Canvas::round(int x, int y, int w, int hh, int r, uint16_t c) {
  if (off(y, y + hh)) return;
  rect(x, y + r, w, hh - 2 * r, c);
  rect(x + r, y, w - 2 * r, r, c);
  rect(x + r, y + hh - r, w - 2 * r, r, c);
  for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
    int a = disc((r - i) * (r - i) + (r - j) * (r - j), r);
    blend(x + i, y + j, c, a); blend(x + w - 1 - i, y + j, c, a);
    blend(x + i, y + hh - 1 - j, c, a); blend(x + w - 1 - i, y + hh - 1 - j, c, a);
  }
}

void Canvas::line(int x1, int y1, int x2, int y2, int t, uint16_t c) {
  int lo = (y1 < y2 ? y1 : y2) - t, hi = (y1 > y2 ? y1 : y2) + t;
  if (off(lo, hi + 1)) return;
  int xl = (x1 < x2 ? x1 : x2) - t, xh = (x1 > x2 ? x1 : x2) + t;
  float dx = x2 - x1, dy = y2 - y1, len2 = dx * dx + dy * dy;
  for (int y = lo < y0 ? y0 : lo; y <= hi && y < y0 + h; y++) for (int x = xl; x <= xh; x++) {
    float u = len2 ? ((x - x1) * dx + (y - y1) * dy) / len2 : 0;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    float ex = x - x1 - u * dx, ey = y - y1 - u * dy;
    int a = int((t / 2.0f + 0.5f - sqrtf(ex * ex + ey * ey)) * 16);
    if (a > 0) blend(x, y, c, a > 16 ? 16 : a);
  }
}

void Canvas::ring(int cx, int cy, int r, int t, int pm, uint16_t c) {
  if (pm <= 0 || off(cy - r, cy + r + 1)) return;
  float ang = pm * 2 * float(M_PI) / 1000;
  int ex = int(sinf(ang) * 1024), ey = int(-cosf(ang) * 1024);
  int in = r - t, skip = (in - 1) * (in - 1);
  for (int y = cy - r < y0 ? y0 : cy - r; y <= cy + r && y < y0 + h; y++) for (int x = cx - r; x <= cx + r; x++) {
    int dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy;
    if (d2 < skip) continue;
    if (pm < 1000) {
      bool before = ex * dy - ey * dx <= 0;  // anticlockwise of the end point
      if (pm <= 500 ? (dx < 0 || !before) : (dx < 0 && !before)) continue;
    }
    int a = disc(d2, r) - disc(d2, in);
    if (a > 0) blend(x, y, c, a);
  }
}

void Canvas::moon(int cx, int cy, int r, int phase, uint16_t lit, uint16_t dark) {
  if (off(cy - r, cy + r + 1)) return;
  circle(cx, cy, r, dark);
  float k = cosf(phase * 2 * float(M_PI) / 1000);
  for (int y = cy - r < y0 ? y0 : cy - r; y <= cy + r && y < y0 + h; y++) {
    float half = sqrtf(float(r * r - (y - cy) * (y - cy)));
    for (int x = cx - r; x <= cx + r; x++) {
      // Waxing: lit on the right. Waning: mirror image (northern hemisphere view).
      float d = phase < 500 ? (x - cx) - k * half : -(x - cx) - k * half;
      int edge = int((d + 0.5f) * 16);
      int a = disc((x - cx) * (x - cx) + (y - cy) * (y - cy), r);
      if (edge < a) a = edge;
      if (a > 0) blend(x, y, lit, a);
    }
  }
}

int Canvas::text(const Font &f, int x, int y, const char *s, uint16_t c, Align al) {
  if (al != LEFT) { int w = textWidth(f, s); x -= al == CENTER ? w / 2 : w; }
  if (off(y - f.line, y + f.line / 2)) return x;
  Glyph g;
  while (*s) {
    if (!find(f, nextCp(s), g)) continue;
    int top = y + g.y;
    for (int j = top < y0 ? y0 - top : 0; j < g.h && top + j < y0 + h; j++)
      for (int i = 0; i < g.w; i++) {
        uint32_t n = uint32_t(j) * g.w + i;
        uint8_t b;                               // coverage, scaled to 0..15
        if (f.bits == 4) { b = pgm_read_byte(f.data + g.off + n / 2); b = n & 1 ? b & 15 : b >> 4; }
        else b = (pgm_read_byte(f.data + g.off + n / 4) >> (6 - n % 4 * 2) & 3) * 5;
        if (b) blend(x + g.x + i, top + j, c, b == 15 ? 16 : b);
      }
    x += g.adv;
  }
  return x;
}

static size_t copyFit(const Font &f, const char *s, size_t n, int maxw, char *out, size_t cap) {
  if (n >= cap - 4) n = cap - 4;
  while (n && (textWidth(f, s, n) > maxw || (s[n] & 0xC0) == 0x80)) n--;
  memcpy(out, s, n);
  out[n] = 0;
  return n;
}

void Canvas::fit(const Font &f, int x, int y, int maxw, const char *s, uint16_t c, Align a) {
  if (off(y - f.line, y + f.line / 2)) return;
  char t[100];
  size_t len = strlen(s);
  if (copyFit(f, s, len, maxw, t, sizeof t) < len) {
    size_t n = copyFit(f, s, len, maxw - textWidth(f, "…"), t, sizeof t);
    strcpy(t + n, "…");
  }
  text(f, x, y, t, c, a);
}

void Canvas::wrap(const Font &f, int cx, int y, int maxw, int lines, const char *s, uint16_t c) {
  while (*s && lines--) {
    while (*s == ' ' || *s == '\n') s++;
    if (!lines) { fit(f, cx, y, maxw, s, c, CENTER); return; }
    char t[100];
    size_t para = strcspn(s, "\n"), n = copyFit(f, s, para, maxw, t, sizeof t), cut = n;
    if (n < para) {
      while (cut && s[cut] != ' ') cut--;
      if (!cut) cut = n;       // one very long word
      if (!cut) return;        // not even one character fits
    }
    t[cut] = 0;
    text(f, cx, y, t, c, CENTER);
    s += cut;
    y += f.line;
  }
}
