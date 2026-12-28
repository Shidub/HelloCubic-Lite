#!/usr/bin/env python3
"""Build OpenCube on Linux x86-64 with nothing but Python 3.9+, git and a network connection.
Downloads the pinned ESP8266 Arduino core, compiler and libraries into .deps/ once,
then writes dist/OpenCube-<version>.bin. 
  build.py test   checks the drawing and timer code and writes screenshots
  build.py emu    runs the whole firmware in an emulator against the end-to-end test
                  (after a normal build; needs make, g++ and Pillow)"""
import concurrent.futures as cf, gzip, hashlib, os, pathlib, shutil, subprocess, sys, tarfile, urllib.request, zipfile

ROOT = pathlib.Path(__file__).resolve().parent
VERSION = "1.0.0"
DEPS = pathlib.Path(os.environ.get("OPENCUBE_DEPS", ROOT / ".deps"))
OUT = ROOT / ".build"
GH = "https://github.com/"
CORE = (GH + "esp8266/Arduino/releases/download/3.1.2/esp8266-3.1.2.zip",
        "b3f47686d7783c120c2f10bf82788f921c53db8642cc87012599abb6e335b182")
GCC = (GH + "earlephilhower/esp-quick-toolchain/releases/download/3.1.0-gcc10.3/x86_64-linux-gnu.xtensa-lx106-elf-e5f9fec.220621.tar.gz",
       "89d21f38a516e34e0bb44df7e30ef6b1bc2f7f125aae3b7986e5cae545a3ed83")
MKFS = (GH + "earlephilhower/esp-quick-toolchain/releases/download/3.1.0-gcc10.3/x86_64-linux-gnu.mklittlefs-30b7fc1.220621.tar.gz",
        "a6784c353391327aa53a88d33a935a54d8e160105e6ec9a80c85809ef64df68d")
LIBS = {"tjpg": ("Bodmer/TJpg_Decoder", "71bfc2607b6963ee3334ff6f601345c5d2b7a8da"),
        "animatedgif": ("bitbank2/AnimatedGIF", "9cc9ef94994372d725d741db8a726d6492434320"),
        "arduinojson": ("bblanchon/ArduinoJson", "08720295f3199d7febbaf2bbe73e97ff1ea98a51"),
        "pubsubclient": ("knolleary/pubsubclient", "4eb0dc703522f687bbe4629b8252b0d71e6771f2")}
MAX_SIZE = 0x7F000                          # old and new image must fit in 1 MB together during a web update


def run(*a, **k): subprocess.run([str(x) for x in a], check=True, **k)

def fetch(url, sha, probe):
    if (DEPS / probe).exists(): return
    DEPS.mkdir(parents=True, exist_ok=True)
    f = DEPS / url.rsplit("/", 1)[1]
    print("downloading", f.name)
    with urllib.request.urlopen(url) as r, open(f, "wb") as o: shutil.copyfileobj(r, o)
    got = hashlib.sha256(f.read_bytes()).hexdigest()
    if got != sha: f.unlink(); sys.exit(f"checksum mismatch for {url}: {got}")
    (zipfile.ZipFile(f) if f.suffix == ".zip" else tarfile.open(f)).extractall(DEPS)
    f.unlink()

def library(name, repo, rev):
    d = DEPS / name
    if (d / ".git").exists() and subprocess.run(["git", "-C", str(d), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip() == rev: return
    shutil.rmtree(d, ignore_errors=True)
    run("git", "init", "-q", d)
    run("git", "-C", d, "fetch", "-q", "--depth", "1", GH + repo, rev)
    run("git", "-C", d, "checkout", "-q", "FETCH_HEAD")

def test():
    OUT.mkdir(exist_ok=True)
    run("g++", "-std=c++17", "-Wall", "-Wextra", "-g", "-fsanitize=address,undefined", ROOT / "sim/sim.cpp",
        *[ROOT / "src" / f for f in ("gfx.cpp", "faces.cpp", "model.cpp")], "-o", OUT / "sim")
    shots = OUT / "shots"; shots.mkdir(exist_ok=True)
    run(OUT / "sim", shots)
    print("screenshots in", shots)

def emu():
    fetch(*MKFS, "mklittlefs/mklittlefs")
    env = {**os.environ, "OPENCUBE_DEPS": str(DEPS), "MKLITTLEFS": str(DEPS / "mklittlefs/mklittlefs")}
    log = OUT / "emu.log"
    with open(log, "w") as f:
        if subprocess.run([str(ROOT / "emu/build.sh")], env=env, stdout=f, stderr=f).returncode: sys.exit(f"emulator build failed, see {log}")
    sys.exit(subprocess.run([sys.executable, str(ROOT / "emu/test.py")], env=env).returncode)

def main():
    fetch(*CORE, "esp8266-3.1.2/platform.txt")
    fetch(*GCC, "xtensa-lx106-elf/bin/xtensa-lx106-elf-gcc")
    for n, (r, c) in LIBS.items(): library(n, r, c)
    core = DEPS / "esp8266-3.1.2"; sdk = core / "tools/sdk"; bin_ = DEPS / "xtensa-lx106-elf/bin"; tool = str(bin_ / "xtensa-lx106-elf-")
    OUT.mkdir(exist_ok=True)
    page = gzip.compress((ROOT / "web/index.html").read_bytes(), 9, mtime=0)
    text = "#pragma once\n#include <pgmspace.h>\nstatic const uint8_t PAGE[] PROGMEM={" + ",".join(map(str, page)) + "};\n"
    if not (OUT / "page.h").exists() or (OUT / "page.h").read_text() != text: (OUT / "page.h").write_text(text)
    libs = [core / "libraries" / l for l in ("ESP8266WiFi", "ESP8266WebServer", "ESP8266HTTPClient", "ESP8266mDNS", "DNSServer", "LittleFS", "SPI")]
    libs += [DEPS / n for n in LIBS]
    srcs = [ROOT / "src", OUT] + [l / "src" if (l / "src").is_dir() else l for l in libs]
    inc = [sdk / "include", sdk / "lwip2/include", sdk / "libc/xtensa-lx106-elf/include", core / "cores/esp8266", core / "variants/generic", DEPS / "xtensa-lx106-elf/include", *srcs]
    defs = (f'-D__ets__ -DICACHE_FLASH -U__STRICT_ANSI__ -D_GNU_SOURCE -DESP8266 -DNONOSDK22x_190703=1 -DF_CPU=160000000L -DLWIP_OPEN_SRC '
            f'-DTCP_MSS=536 -DLWIP_FEATURES=1 -DLWIP_IPV6=0 -DARDUINO=10819 -DARDUINO_ESP8266_GENERIC -DARDUINO_ARCH_ESP8266 -DLED_BUILTIN=2 '
            f'-DFLASHMODE_DIO -DMMU_IRAM_SIZE=0x8000 -DMMU_ICACHE_SIZE=0x8000 -DVTABLES_IN_FLASH -DARDUINOJSON_USE_LONG_LONG=1 -DARDUINOJSON_USE_DOUBLE=0 -DARDUINOJSON_ENABLE_PROGMEM=0').split()
    defs += ['-DARDUINO_BOARD="ESP8266_GENERIC"', '-DARDUINO_BOARD_ID="generic"', f'-DVERSION="{VERSION}"']
    common = "-c -Os -g -free -fipa-pta -Werror=return-type -mlongcalls -mtext-section-literals -falign-functions=4 -MMD -ffunction-sections -fdata-sections -fno-exceptions".split()
    cflags = "-std=gnu17 -Wpointer-arith -Wno-implicit-function-declaration -Wl,-EL -fno-inline-functions -nostdlib -w".split()
    files = sorted(p for d in [core / "cores/esp8266", *srcs] for p in (d.rglob("*") if d.is_relative_to(core) else d.glob("*")) if p.suffix in (".c", ".cpp", ".S"))
    files = [f for f in files if f.name != "TJpg_Decoder.cpp" and not f.name.startswith(("s3_", "p4_"))]
    newest = max(p.stat().st_mtime for p in [*(ROOT / "src").iterdir(), OUT / "page.h", ROOT / "build.py"])
    jobs, objs, core_objs = [], [], []
    for f in files:
        mine = f.is_relative_to(ROOT / "src")
        o = OUT / "obj" / (hashlib.md5(str(f).encode()).hexdigest()[:8] + "_" + f.name + ".o")
        (core_objs if f.is_relative_to(DEPS) else objs).append(o)
        if o.exists() and o.stat().st_mtime > (newest if mine else (ROOT / "build.py").stat().st_mtime): continue
        if f.suffix == ".cpp": c = [tool + "g++", *common, "-fno-rtti", "-std=gnu++17", *(["-Wall", "-Wextra"] if mine else ["-w"])]
        elif f.suffix == ".c": c = [tool + "gcc", *common, *cflags]
        else: c = [tool + "gcc", "-c", "-g", "-x", "assembler-with-cpp", "-MMD", "-mlongcalls"]
        jobs.append([*c, *defs, *[a for i in inc for a in (("-I" if (i in srcs[:2]) or not mine else "-isystem"), str(i))], str(f), "-o", str(o)])
    (OUT / "obj").mkdir(exist_ok=True)
    print(f"compiling {len(jobs)} of {len(files)} files")
    with cf.ThreadPoolExecutor(os.cpu_count()) as ex:
        for j, r in zip(jobs, ex.map(lambda j: subprocess.run(j, capture_output=True, text=True), jobs)):
            if r.stderr: print(r.stderr)
            if r.returncode: sys.exit("failed: " + j[-3])
    pre = [tool + "gcc", "-CC", "-E", "-P", "-DVTABLES_IN_FLASH", "-DMMU_IRAM_SIZE=0x8000", "-DMMU_ICACHE_SIZE=0x8000"]
    run(*pre, "-x", "c", sdk / "ld/eagle.flash.4m3m.ld", "-o", OUT / "local.eagle.flash.ld")
    run(*pre, sdk / "ld/eagle.app.v6.common.ld.h", "-o", OUT / "local.eagle.app.v6.common.ld")
    elf = OUT / "opencube.elf"
    ar = OUT / "core.a"; ar.unlink(missing_ok=True)   # an archive, so unused parts of the core and libraries are left out
    run(tool + "ar", "crs", ar, *core_objs)
    run(tool + "gcc", "-fno-exceptions", f"-Wl,-Map,{OUT}/opencube.map", "-g", "-w", "-Os", "-nostdlib", "-Wl,--no-check-sections", "-u", "app_entry",
        "-Wl,-static", f"-L{sdk}/lib", f"-L{sdk}/lib/NONOSDK22x_190703", f"-L{sdk}/ld", f"-L{OUT}", f"-L{sdk}/libc/xtensa-lx106-elf/lib",
        "-Tlocal.eagle.flash.ld", "-Wl,--gc-sections", "-Wl,-wrap,system_restart_local", "-Wl,-wrap,spi_flash_read", "-o", elf, "-Wl,--start-group", *objs, ar,
        *"-lhal -lphy -lpp -lnet80211 -llwip2-536-feat -lwpa -lcrypto -lmain -lwps -lbearssl -lespnow -lsmartconfig -lairkiss -lwpa2 -lstdc++ -lm -lc -lgcc".split(), "-Wl,--end-group")
    dist = ROOT / "dist"; dist.mkdir(exist_ok=True)
    out = dist / f"OpenCube-{VERSION}.bin"
    run(sys.executable, "-I", core / "tools/elf2bin.py", "--eboot", core / "bootloaders/eboot/eboot.elf", "--app", elf, "--flash_mode", "dio", "--flash_freq", "40",
        "--flash_size", "4M", "--path", bin_, "--out", out)
    run(sys.executable, "-I", core / "tools/sizes.py", "--elf", elf, "--path", bin_, "--mmu", "-DMMU_IRAM_SIZE=0x8000 -DMMU_ICACHE_SIZE=0x8000")
    size = out.stat().st_size
    print(f"{out.name}: {size} bytes, sha256 {hashlib.sha256(out.read_bytes()).hexdigest()}")
    if size > MAX_SIZE: sys.exit(f"too big for web updates (limit {MAX_SIZE})")
    # a third less to send; the bootloader unpacks it
    (dist / f"{out.name}.gz").write_bytes(gzip.compress(out.read_bytes(), 9, mtime=0))

if __name__ == "__main__": {"test": test, "emu": emu}.get(" ".join(sys.argv[1:]), main)()
