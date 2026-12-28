#pragma once
#include <Arduino.h>
#include <functional>
#include "gfx.h"
namespace display {
void begin();
void orient(bool mirror, bool flip);
void brightness(uint8_t percent);
void render(const std::function<void(Canvas &)> &draw);         // sends only the bands that changed
void push(int x, int y, int w, int h, uint16_t *bigEndian);     // direct pixels, clipped to the screen
void black();
}
