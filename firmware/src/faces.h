#pragma once
#include "gfx.h"
#include "model.h"
void drawFace(Canvas &c, const Model &m, FaceId f);
void drawNotice(Canvas &c, const Model &m, const Notice &n);
void drawRing(Canvas &c, const Model &m, const char *title);         // alarm / timer finished
void drawMessage(Canvas &c, const char *title, const char *body, uint16_t color);
void drawSetup(Canvas &c, const char *ssid, const char *pass, const char *ip);
