// Shows JPEG and GIF files from /image, the same folder the factory firmware uses.
#include "media.h"
#include <AnimatedGIF.h>
#include <LittleFS.h>
#include <memory>
#include <new>
#include <tjpgd.h>
#include "display.h"

namespace media {
const char DIR[] = "/image";
static String current, wanted;
static AnimatedGIF *gif = nullptr;
static uint32_t shownAt = 0, frameAt = 0;
static bool nothing = false, showing = false;
static int ox, oy, frames;
static File file;

bool supported(const String &n) {
  String l = n; l.toLowerCase();
  return l.endsWith(".jpg") || l.endsWith(".jpeg") || l.endsWith(".gif");
}

// TJpgDec works in 3.5 KB of RAM; larger decoders do not fit beside WiFi and the web server.
static size_t jread(JDEC *, uint8_t *b, size_t n) {
  if (b) return file.read(b, n);
  return file.seek(n, SeekCur) ? n : 0;
}
static int jdraw(JDEC *, void *px, JRECT *r) {
  display::push(ox + r->left, oy + r->top, r->right - r->left + 1, r->bottom - r->top + 1, static_cast<uint16_t *>(px));
  yield();
  return 1;
}
static bool jpeg(const String &path) {
  std::unique_ptr<uint32_t[]> work(new (std::nothrow) uint32_t[TJPGD_WORKSPACE_SIZE / 4]);
  file = LittleFS.open(path, "r");
  JDEC j;
  bool ok = work && file && jd_prepare(&j, jread, work.get(), TJPGD_WORKSPACE_SIZE, nullptr) == JDR_OK;
  if (ok) {
    int s = 0;                                 // shrink by up to 8x to fit
    while (s < 3 && ((j.width >> s) > SCREEN || (j.height >> s) > SCREEN)) s++;
    ox = (SCREEN - (j.width >> s)) / 2; oy = (SCREEN - (j.height >> s)) / 2;
    j.swap = true;                             // big-endian pixels
    display::black();
    ok = jd_decomp(&j, jdraw, s) == JDR_OK;
  }
  file.close();
  return ok;
}

static void *gopen(const char *n, int32_t *size) {
  file = LittleFS.open(n, "r");
  if (!file) return nullptr;
  *size = file.size();
  return &file;
}
static void gclose(void *) { file.close(); }
static int32_t gread(GIFFILE *f, uint8_t *b, int32_t n) {
  if (n > f->iSize - f->iPos) n = f->iSize - f->iPos;
  if (n <= 0) return 0;
  n = file.read(b, n);
  f->iPos = file.position();
  return n;
}
static int32_t gseek(GIFFILE *f, int32_t p) {
  if (p < 0) p = 0;
  if (p >= f->iSize) p = f->iSize - 1;
  file.seek(p);
  return f->iPos = p;
}
static void gdraw(GIFDRAW *d) {
  static uint16_t row[SCREEN];
  int y = oy + d->iY + d->y, w = min(d->iWidth, SCREEN), x = ox + d->iX;
  if (y < 0 || y >= SCREEN) return;
  uint8_t *s = d->pPixels;
  bool clear = d->ucHasTransparency, restore = clear && d->ucDisposalMethod == 2;
  for (int i = 0; i < w;) {                    // send each opaque run
    int n = 0;
    while (i + n < w && !(clear && !restore && s[i + n] == d->ucTransparent)) {
      uint8_t p = s[i + n];
      row[n++] = restore && p == d->ucTransparent ? 0 : d->pPalette[p];
    }
    if (n) display::push(x + i, y, n, 1, row);
    i += n;
    while (i < w && clear && !restore && s[i] == d->ucTransparent) i++;
  }
}
static bool startGif(const String &path) {
  if (ESP.getMaxFreeBlockSize() < sizeof(AnimatedGIF) + 3000) return false;  // leave room for the network
  gif = new (std::nothrow) AnimatedGIF;
  if (!gif) return false;
  gif->begin(GIF_PALETTE_RGB565_BE);
  if (!gif->open(path.c_str(), gopen, gclose, gread, gseek, gdraw)) { delete gif; gif = nullptr; return false; }
  ox = (SCREEN - gif->getCanvasWidth()) / 2; oy = (SCREEN - gif->getCanvasHeight()) / 2;
  display::black();
  frameAt = millis();
  frames = 0;
  return true;
}

void stop() {
  if (gif) { gif->close(); delete gif; gif = nullptr; }
  showing = nothing = false;
}
void select(const String &n) { wanted = n; stop(); }
void makeRoom() { if (gif && ESP.getFreeHeap() < 14000) stop(); }
bool empty() { return nothing; }

// The file after `current`, wrapping to the first one.
static String next() {
  String first, after;
  Dir d = LittleFS.openDir(DIR);
  while (d.next()) {
    String n = d.fileName();
    if (!d.isFile() || !supported(n)) continue;
    if (!first.length() || n < first) first = n;
    if (n > current && (!after.length() || n < after)) after = n;
  }
  return after.length() ? after : first;
}
static bool open(const String &n) {
  String path = String(DIR) + "/" + n, l = n; l.toLowerCase();
  current = n;
  return l.endsWith(".gif") ? startGif(path) : jpeg(path);
}

void show(uint16_t seconds) {
  uint32_t now = millis();
  if (nothing) { if (now - shownAt > 10000) nothing = false; return; }
  if (!showing || now - shownAt >= seconds * 1000UL) {
    String n = wanted.length() ? wanted : next();
    wanted = "";
    if (showing && n == current) shownAt = now;  // only one file: leave it up
    else {
      stop();
      String firstTried = n;
      bool ok = false;
      for (int tries = 0; n.length() && tries < 8 && !(ok = open(n)); tries++) {
        yield();
        n = next();
        if (n == firstTried) break;
      }
      shownAt = millis();
      showing = ok; nothing = !ok;
      if (!ok) return;
    }
  }
  if (gif && int32_t(millis() - frameAt) >= 0) {
    int wait = 0;
    uint32_t t = millis();
    int r = gif->playFrame(false, &wait);
    // Trailing junk after the last frame is reported as an error; just loop then.
    if (r < 0 && !frames) { stop(); nothing = true; shownAt = millis(); return; }
    if (r <= 0) { gif->reset(); frames = 0; } else frames++;
    frameAt = t + max(wait, 20);
  }
}
}
