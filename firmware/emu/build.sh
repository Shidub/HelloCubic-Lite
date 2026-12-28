#!/bin/sh
# Builds the whole firmware as a PC program with the ESP8266 core's own emulator.
# Run build.py once first (it downloads the core). Then: OPENCUBE_SCREEN=screen.ppm .build/emu/opencube -f -L 2900
set -e
cd "$(dirname "$0")/.."
R=$PWD; H=$R/.build/host
mkdir -p "$H" .build/emu
[ -d "$H/esp8266-3.1.2" ] || cp -r "${OPENCUBE_DEPS:-$R/.deps}/esp8266-3.1.2" "$H/"
D=${OPENCUBE_DEPS:-$R/.deps}
sed -i "s/return 20000;/return 40000;/" "$H/esp8266-3.1.2/tests/host/common/MockEsp.cpp"   # largest free block
mkdir -p "$H/src"; cp src/*.cpp src/*.h .build/page.h "$H/src/"; cp "$D"/tjpg/src/tjpgd* "$H/src/"; cp "$D"/animatedgif/src/* "$D"/pubsubclient/src/* "$H/src/"
rm -rf "$H/emu"; cp -r emu "$H/"
sed -i "s/<SPI.h>/\"fake_panel.h\"/" "$H/src/display.cpp"
cd "$H/esp8266-3.1.2/tests/host"
# glibc 2.38+ has its own strlcpy/strlcat
if echo '#include <string.h>
int main(){return strlcpy(0,0,0);}' | cc -D_GNU_SOURCE -fsyntax-only -Werror=implicit-function-declaration -x c - 2>/dev/null; then
  sed -i 's/^.*size_t strl\(cpy\|cat\).*;$//' common/mock.h; : > common/strl.cpp
fi
make -j"$(nproc)" FORCE32=0 OPTZ=-O1 USERCFLAGS="-fpermissive -w -g -I$H/emu -I$H/src -I$D/arduinojson/src -DARDUINOJSON_ENABLE_PROGMEM=0 -DF_CPU=160000000L -DVERSION='\"emulator\"' -DFORECAST_API='\"http://127.0.0.1:9180\"' -DAIR_API='\"http://127.0.0.1:9180\"' $EMUFLAGS" USERLDFLAGS="$EMUFLAGS" \
  USERCSOURCES="$H/src/tjpgd.c" USERCXXSOURCES="$(ls "$H"/src/*.cpp | tr '\n' ' ')" "$H/emu/opencube/opencube"
cp bin/opencube/opencube "$R/.build/emu/opencube"
