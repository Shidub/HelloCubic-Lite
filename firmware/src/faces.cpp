#include "faces.h"
#include <stdio.h>

// Black is transparent through the prism, so every face sits on pure black.
static constexpr uint16_t WHITE = 0xFFFF, GREY = rgb(0x9AA4B2), DIM = rgb(0x2A313B),
  SUN = rgb(0xFFB81C), CLOUD = rgb(0xDCE6F0), DARKCLOUD = rgb(0x8896A8), RAIN = rgb(0x3FA9F5),
  RED = rgb(0xFF5A4F), GREEN = rgb(0x3DDC84), MOON = rgb(0xF4E9C8);
static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

// FM has Western European letters; FS also covers Polish, Czech, Turkish and so on.
static const Font &big(const char *s) { return covers(FM, s) ? FM : FS; }

static int temp(const Model &m, int t) {  // 0.1 C -> whole display degrees, rounded
  if (m.fahrenheit) t = t * 9 / 5 + 320;
  return (t + (t < 0 ? -5 : 5)) / 10;
}
static int hour(const Model &m, int h) { return m.h12 ? (h % 12 ? h % 12 : 12) : h; }
static void clockStr(const Model &m, char *o, size_t n, int minutes) {
  int h = minutes / 60;
  snprintf(o, n, m.h12 ? "%d:%02d%s" : "%02d:%02d%s", hour(m, h), minutes % 60, m.h12 ? (h < 12 ? "am" : "pm") : "");
}
static void dateStr(const Model &m, char *o, size_t n) {
  const char *d = DAYS[m.wday % 7], *mo = MONTHS[(m.mon - 1) % 12];
  if (m.dateFmt == 1) snprintf(o, n, "%s %s %d", d, mo, m.mday);
  else if (m.dateFmt == 2) snprintf(o, n, "%04d-%02d-%02d", m.year, m.mon, m.mday);
  else snprintf(o, n, "%s %d %s", d, m.mday, mo);
}

static void cloud(Canvas &c, int x, int y, int s, uint16_t col) {  // centred at x,y; s = width
  c.circle(x - s / 4, y + s / 20, s / 5, col);
  c.circle(x + s / 20, y - s / 9, s / 4, col);
  c.circle(x + s / 3, y + s / 12, s / 6, col);
  c.round(x - s * 9 / 20, y + s / 20, s * 19 / 20, s / 5, s / 10, col);
}
static void sun(Canvas &c, int x, int y, int r, uint32_t ms) {
  static const int8_t D[8][2] = {{16, 0}, {11, 11}, {0, 16}, {-11, 11}, {-16, 0}, {-11, -11}, {0, -16}, {11, -11}};
  c.circle(x, y, r * 5 / 8, SUN);
  int pulse = r > 20 && ms / 800 % 2;
  for (auto &d : D) {
    int a = r * 13 / 16, b = r + pulse * 2;
    c.line(x + d[0] * a / 16, y + d[1] * a / 16, x + d[0] * b / 16, y + d[1] * b / 16, r / 9 + 1, SUN);
  }
}
static void icon(Canvas &c, int x, int y, int s, uint8_t code, bool day, uint32_t ms) {
  if (y + s < c.y0 || y - s > c.y0 + c.h) return;
  bool big = s >= 60;
  if (!big) ms = 0;                               // small icons stand still
  if (code <= 1) {
    if (day) sun(c, x, y, s / 2, ms);
    else c.moon(x, y, s * 2 / 5, 150, MOON, 0);
    return;
  }
  if (code == 2) {
    if (day) sun(c, x + s / 5, y - s / 6, s / 3, ms);
    else c.moon(x + s / 5, y - s / 6, s / 4, 150, MOON, 0);
    cloud(c, x - s / 12, y + s / 8, s * 4 / 5, CLOUD);
    return;
  }
  if (code == 3) { cloud(c, x + s / 7, y - s / 9, s * 3 / 5, DARKCLOUD); cloud(c, x - s / 12, y + s / 12, s * 4 / 5, CLOUD); return; }
  if (code <= 48) {
    cloud(c, x, y - s / 6, s * 4 / 5, DARKCLOUD);
    for (int i = 0; i < 2; i++) c.line(x - s / 3 + i * s / 10, y + s / 4 + i * s / 7, x + s / 4 + i * s / 10, y + s / 4 + i * s / 7, s / 16 + 1, GREY);
    return;
  }
  bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86, storm = code >= 95;
  cloud(c, x, y - s / 6, s * 9 / 10, storm ? DARKCLOUD : CLOUD);
  int fall = s / 4, shift = big ? ms / 25 % fall : fall / 2;
  for (int i = 0; i < 3; i++) {
    int px = x + (i - 1) * s / 4, py = y + s / 6 + (shift + i * fall / 3) % fall;
    if (storm && i == 1) continue;
    if (snow) c.circle(px, py + s / 14, s / 20 + 1, WHITE);
    else c.line(px, py, px - s / 22, py + s / 8, s / 24 + 1, RAIN);
  }
  if (storm && !(ms / 150 % 14 == 13)) {
    c.line(x + s / 14, y + s / 12, x - s / 12, y + s / 4, s / 16 + 1, SUN);
    c.line(x - s / 12, y + s / 4, x + s / 12, y + s / 4, s / 16 + 1, SUN);
    c.line(x + s / 12, y + s / 4, x - s / 14, y + s * 9 / 20, s / 16 + 1, SUN);
  }
}

static void timeRow(Canvas &c, const Model &m, int y, uint16_t hc, uint16_t mc) {
  char h[4], mi[4];
  snprintf(h, sizeof h, m.h12 ? "%d" : "%02d", hour(m, m.hour));
  snprintf(mi, sizeof mi, "%02d", m.min);
  int colon = textWidth(FXL, ":"), w = textWidth(FXL, h) + colon + textWidth(FXL, mi), x = (SCREEN - w) / 2;
  x = c.text(FXL, x, y, h, hc);
  if (!m.blink || m.sec % 2 == 0) c.text(FXL, x, y - 5, ":", GREY);
  c.text(FXL, x + colon, y, mi, mc);
}

static void weatherFace(Canvas &c, const Model &m) {
  char b[48];
  if (m.wx.ok) {
    icon(c, 58, 60, 88, m.wx.code, m.wx.day, m.ms);
    snprintf(b, sizeof b, "%d°", temp(m, m.wx.temp));
    c.text(FL, 226, 58, b, WHITE, RIGHT);
    c.fit(FS, 226, 82, 112, wmoName(m.wx.code), m.accent, RIGHT);
    snprintf(b, sizeof b, "%d° / %d°", temp(m, m.wx.days[0].hi), temp(m, m.wx.days[0].lo));
    c.text(FS, 226, 104, b, GREY, RIGHT);
  } else {
    c.text(FM, 120, 60, m.city[0] ? "Getting weather…" : "Set your city", GREY, CENTER);
  }
  timeRow(c, m, 184, m.color, m.accent);
  dateStr(m, b, sizeof b);
  c.text(FM, 120, 222, b, GREY, CENTER);
}

static void clockFace(Canvas &c, const Model &m) {
  char b[16];
  snprintf(b, sizeof b, m.h12 ? "%d" : "%02d", hour(m, m.hour));
  c.text(FXXL, 112, 112, b, m.color, CENTER);
  snprintf(b, sizeof b, "%02d", m.min);
  c.text(FXXL, 112, 228, b, m.accent, CENTER);
  // Seconds as a slim bar on the right-hand edge
  c.round(226, 10, 6, 218, 3, DIM);
  int len = 6 + 212 * m.sec / 59;
  c.round(226, 228 - len, 6, len, 3, GREY);
}

static void forecastFace(Canvas &c, const Model &m) {
  char b[24];
  c.fit(big(m.city), 120, 30, 224, m.city[0] ? m.city : "Forecast", m.color, CENTER);
  if (!m.wx.ok) { c.text(FM, 120, 130, m.city[0] ? "Getting weather…" : "Set your city", GREY, CENTER); return; }
  int lo = 9999, hi = -9999;
  for (auto &d : m.wx.days) { if (d.lo < lo) lo = d.lo; if (d.hi > hi) hi = d.hi; }
  if (hi == lo) hi++;
  for (int i = 0; i < 4; i++) {
    const Day &d = m.wx.days[i];
    int y = 48 + i * 48;
    bool wet = d.rain >= 20;
    c.text(FS, 8, y + (wet ? 19 : 29), i ? DAYS[(m.wday + i) % 7] : "Today", i ? GREY : WHITE);
    icon(c, 82, y + 22, 36, d.code, true, 0);
    if (wet) { snprintf(b, sizeof b, "%d%%", d.rain); c.text(FS, 8, y + 39, b, RAIN); }
    snprintf(b, sizeof b, "%d°", temp(m, d.lo)); c.text(FS, 138, y + 29, b, GREY, RIGHT);
    snprintf(b, sizeof b, "%d°", temp(m, d.hi)); c.text(FS, 234, y + 29, b, WHITE, RIGHT);
    c.round(146, y + 20, 48, 6, 3, DIM);
    int a = 146 + 42 * (d.lo - lo) / (hi - lo), z = 152 + 42 * (d.hi - lo) / (hi - lo);
    c.round(a, y + 20, z - a, 6, 3, m.accent);
  }
}

static void skyFace(Canvas &c, const Model &m) {
  char b[32], t1[12], t2[12];
  int p = moonPhase(m.epoch);
  c.moon(66, 68, 50, p, MOON, DIM);
  c.wrap(FM, 180, 62, 112, 2, moonName(p), WHITE);
  if (m.wx.ok && m.wx.rise >= 0 && m.wx.set > m.wx.rise) {
    int now = m.hour * 60 + m.min, span = m.wx.set - m.wx.rise;
    int at = now < m.wx.rise ? 0 : now > m.wx.set ? 1000 : (now - m.wx.rise) * 1000 / span;
    c.round(16, 156, 208, 6, 3, DIM);
    if (at) c.round(16, 156, 6 + 202 * at / 1000, 6, 3, SUN);
    if (at > 0 && at < 1000) c.circle(19 + 202 * at / 1000, 158, 9, SUN);
    clockStr(m, t1, sizeof t1, m.wx.rise); clockStr(m, t2, sizeof t2, m.wx.set);
    c.text(FS, 16, 144, "Sunrise", GREY); c.text(FS, 224, 144, "Sunset", GREY, RIGHT);
    c.text(FS, 16, 186, t1, WHITE); c.text(FS, 224, 186, t2, WHITE, RIGHT);
  }
  if (m.wx.aqi >= 0) {
    int q = m.wx.aqi;
    const char *n = q <= 50 ? "Good" : q <= 100 ? "Moderate" : q <= 150 ? "Sensitive" : q <= 200 ? "Unhealthy" : "Hazardous";
    snprintf(b, sizeof b, "Air %d  %s", q, n);
    c.text(FM, 120, 224, b, q <= 50 ? GREEN : q <= 100 ? SUN : RED, CENTER);
  }
}

static void timerFace(Canvas &c, const Model &m) {
  const Timer &t = m.timer;
  char b[24];
  if (t.mode == Timer::IDLE) {
    c.ring(120, 120, 112, 10, 1000, DIM);
    snprintf(b, sizeof b, "%02d:%02d", hour(m, m.hour), m.min);
    c.text(FL, 120, 126, b, m.color, CENTER);
    c.text(FS, 120, 160, "No timer running", GREY, CENTER);
    return;
  }
  uint32_t left = t.left(m.ms), s = (left + 999) / 1000;
  uint16_t col = t.mode == Timer::PAUSED ? GREY : t.resting ? GREEN : m.accent;
  c.ring(120, 120, 112, 10, 1000, DIM);
  c.ring(120, 120, 112, 10, t.total ? int(uint64_t(left) * 1000 / t.total) : 0, col);
  if (s >= 3600) snprintf(b, sizeof b, "%d:%02d:%02d", int(s / 3600), int(s / 60 % 60), int(s % 60));
  else snprintf(b, sizeof b, "%02d:%02d", int(s / 60), int(s % 60));
  c.text(FL, 120, 136, b, WHITE, CENTER);
  c.text(FM, 120, 84, t.pomodoro ? (t.resting ? "Break" : "Focus") : "Timer", col, CENTER);
  if (t.mode == Timer::PAUSED) c.text(FS, 120, 172, "Paused", GREY, CENTER);
  else if (t.pomodoro) {                          // finished focus rounds, in sets of four
    int done = t.resting ? (t.rounds + 3) % 4 + 1 : t.rounds % 4;
    for (int i = 0; i < 4; i++) c.circle(96 + i * 16, 168, 4, i < done ? col : DIM);
  }
}

static void valuesFace(Canvas &c, const Model &m) {
  int n = 0;
  for (auto &s : m.slots) if (s.label[0] || s.value[0]) n++;
  if (!n) { c.text(FM, 120, 112, "No values yet", GREY, CENTER); c.text(FS, 120, 140, "Send some via API or MQTT", GREY, CENTER); return; }
  int step = 232 / n, i = 0;
  for (auto &s : m.slots) {
    if (!s.label[0] && !s.value[0]) continue;
    int mid = 4 + step * i + step / 2;
    c.round(4, mid - step / 2 + 6, 5, step - 12, 2, s.color);
    bool numeric = s.value[0] != 0;               // the large font only has digits and a few signs
    for (const char *p = s.value; *p; p++) if (!strchr("0123456789:.-+%/ ", *p)) numeric = false;
    const Font *vf = numeric ? &FL : &FM;
    int uw = s.unit[0] ? textWidth(FS, s.unit) + 5 : 0;
    if (textWidth(*vf, s.value) + uw > (n > 2 ? 140 : 216)) vf = &FM;
    if (n > 2) {                                  // label left, value right
      int room = 206 - uw - textWidth(*vf, s.value);
      if (room > 30) c.fit(FS, 18, mid + 6, room, s.label, GREY);
      if (uw) c.text(FS, 234, mid + vf->cap / 2, s.unit, GREY, RIGHT);
      c.text(*vf, 234 - uw, mid + vf->cap / 2, s.value, s.color, RIGHT);
    } else {
      c.fit(FS, 20, mid - 20, 212, s.label, GREY);
      c.fit(*vf, 20, mid + 26, 212 - uw, s.value, s.color);
      if (uw) c.text(FS, 25 + textWidth(*vf, s.value), mid + 26, s.unit, GREY);
    }
    i++;
  }
}

void drawFace(Canvas &c, const Model &m, FaceId f) {
  c.clear(0);
  if (!m.timeOk && (f == FACE_WEATHER || f == FACE_CLOCK || f == FACE_FORECAST || f == FACE_SKY)) {
    c.text(FM, 120, 126, "Getting the time…", GREY, CENTER);
    return;
  }
  switch (f) {
    case FACE_WEATHER: weatherFace(c, m); break;
    case FACE_CLOCK: clockFace(c, m); break;
    case FACE_FORECAST: forecastFace(c, m); break;
    case FACE_SKY: skyFace(c, m); break;
    case FACE_TIMER: timerFace(c, m); break;
    case FACE_VALUES: valuesFace(c, m); break;
    default: c.text(FM, 120, 112, "No photos yet", GREY, CENTER); c.text(FS, 120, 140, "Add some in the web page", GREY, CENTER);
  }
}

void drawNotice(Canvas &c, const Model &, const Notice &n) {
  c.clear(0);
  c.round(0, 0, 240, 8, 4, n.color);
  c.fit(big(n.title), 120, 48, 228, n.title[0] ? n.title : "Notification", n.color, CENTER);
  c.wrap(big(n.text), 120, 92, 228, 5, n.text, WHITE);
}

void drawRing(Canvas &c, const Model &m, const char *title) {
  bool on = m.ms / 500 % 2;
  c.clear(on ? m.accent : 0);
  uint16_t col = on ? 0 : m.accent;
  char b[12];
  snprintf(b, sizeof b, m.h12 ? "%d:%02d" : "%02d:%02d", hour(m, m.hour), m.min);
  c.text(FXL, 120, 128, b, col, CENTER);
  c.fit(big(title), 120, 180, 228, title, col, CENTER);
}

void drawMessage(Canvas &c, const char *title, const char *body, uint16_t col) {
  c.clear(0);
  c.fit(FM, 120, 92, 228, title, col, CENTER);
  c.wrap(FS, 120, 128, 224, 4, body, GREY);
}

void drawSetup(Canvas &c, const char *ssid, const char *pass, const char *ip) {
  c.clear(0);
  c.text(FM, 120, 34, "WiFi setup", SUN, CENTER);
  static const char *const L[] = {"1. Join this network", "2. Password", "3. Open in a browser"};
  const char *V[] = {ssid, pass, ip};
  for (int i = 0; i < 3; i++) {
    c.text(FS, 120, 70 + i * 60, L[i], GREY, CENTER);
    c.fit(FM, 120, 97 + i * 60, 232, V[i], WHITE, CENTER);
  }
}
