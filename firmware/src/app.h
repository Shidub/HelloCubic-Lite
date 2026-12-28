// Shared state and the commands both the web API and MQTT can issue.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"
#include "model.h"
#ifndef VERSION
#define VERSION "dev"
#endif

extern Model model;
extern bool recovery;                 // entered by power-cycling: the web password is bypassed
extern bool setupMode;                // our own access point is up
String apName();
String apPass();

bool cmdNotify(JsonObjectConst o);    // {"title","text","color","seconds"}
bool cmdFace(const char *name);       // these are not written to flash, so automations may call them often
void cmdBright(int percent);
int brightNow();
FaceId faceNow();
bool cmdValues(JsonArrayConst a);     // [{"label","value","unit","color"}], at most 4
bool cmdTimer(JsonObjectConst o);     // {"action":"start|pomodoro|pause|resume|reset|dismiss","seconds":n}
void configChanged();                 // apply cfg to the running system
void rebootSoon();

namespace weather { void loop(); void refresh(); }
namespace web { void begin(); void loop(); }
namespace mqtt { void loop(); void restart(); bool connected(); }
