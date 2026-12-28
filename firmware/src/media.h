#pragma once
#include <Arduino.h>
namespace media {
void show(uint16_t seconds);   // call often while the photo face is up
bool empty();                  // nothing displayable: draw the placeholder face
void stop();                   // free the decoders and restart from scratch next time
void makeRoom();               // drop a playing GIF (24 KB) if memory is short; it restarts by itself
void select(const String &name);
bool supported(const String &name);
extern const char DIR[];
}
