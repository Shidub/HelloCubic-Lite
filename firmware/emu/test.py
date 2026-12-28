#!/usr/bin/env python3
"""End-to-end test: runs the real firmware in the emulator against a fake weather service and
a tiny MQTT broker. Needs Pillow, and mklittlefs in $MKLITTLEFS. Usage: emu/test.py [binary]"""
import base64, http.server, io, json, os, pathlib, shutil, socket, struct, subprocess, sys, tempfile, threading, time, urllib.error, urllib.parse, urllib.request
from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parent.parent
EXE = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / ".build/emu/opencube").resolve()
T = pathlib.Path(tempfile.mkdtemp()); SCREEN = T / "screen.ppm"; SHOTS = ROOT / ".build/emu/shots"; SHOTS.mkdir(exist_ok=True)
URL = "http://127.0.0.1:9080"; wx_calls = []; wx_ok = True

class Weather(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        wx_calls.append(self.path)
        now = int(time.time()); day = now // 86400 * 86400
        if "air-quality" in self.path: d = {"current": {"us_aqi": 57}}
        else: d = {"utc_offset_seconds": 7200, "junk": "x" * 3000, "current": {"temperature_2m": -3.4, "apparent_temperature": -8, "relative_humidity_2m": 81, "weather_code": 73, "wind_speed_10m": 12.3, "is_day": 1},
                   "daily": {"weather_code": [73, 3, 61, 0], "temperature_2m_max": [1.2, 3, 5.5, 8], "temperature_2m_min": [-6, -2, 0, 1.5], "precipitation_probability_max": [90, None, 60, 0],
                             "sunrise": [day + 6 * 3600] * 4, "sunset": [day + 14 * 3600] * 4}}
        b = json.dumps(d).encode()
        self.send_response(200 if wx_ok else 503); self.end_headers(); self.wfile.write(b)
    def log_message(self, *a): pass

class Broker(threading.Thread):                # one client, QoS 0
    def __init__(self):
        super().__init__(daemon=True); self.s = socket.create_server(("127.0.0.1", 9188)); self.got = {}; self.c = None; self.auth = None; self.subs = []
    def run(self):
        while True:
            c, _ = self.s.accept(); f = c.makefile("rb"); self.c = c
            try:
                while h := f.read(1):
                    n = shift = 0
                    while True:
                        b = f.read(1)[0]; n |= (b & 127) << shift; shift += 7
                        if b < 128: break
                    d = f.read(n); t = h[0] >> 4
                    if t == 1: self.auth = d; c.sendall(b"\x20\x02\0\0")
                    elif t == 3: k = struct.unpack(">H", d[:2])[0]; self.got[d[2:2 + k].decode()] = d[2 + k:].decode()
                    elif t == 8: self.subs.append(d[4:-1].decode()); c.sendall(b"\x90\x03" + d[:2] + b"\0")
                    elif t == 12: c.sendall(b"\xd0\0")
            except OSError: pass
    def send(self, topic, msg):
        p = struct.pack(">H", len(topic)) + topic.encode() + msg.encode(); n = len(p); l = b""
        while True:
            l += bytes([n % 128 | (128 if n > 127 else 0)]); n //= 128
            if not n: break
        self.c.sendall(b"\x30" + l + p)

def call(path, data=None, method=None, headers={"X-OpenCube": "1"}, raw=False):
    if data is not None and not isinstance(data, bytes): data = json.dumps(data).encode()
    r = urllib.request.Request(URL + path, data, {"Content-Type": "application/json", **headers}, method=method)
    try:
        with urllib.request.urlopen(r, timeout=40) as x: b = x.read(); return (x.status, b if raw else json.loads(b))
    except urllib.error.HTTPError as e: return e.code, e.read()

def upload(path, name, blob, headers={"X-OpenCube": "1"}):
    body = b'--XX\r\nContent-Disposition: form-data; name="file"; filename="%s"\r\nContent-Type: application/octet-stream\r\n\r\n' % name.encode() + blob + b"\r\n--XX--\r\n"
    return call(path, body, headers={"Content-Type": "multipart/form-data; boundary=XX", **headers})[0]

def screen(name):
    time.sleep(0.6)
    for _ in range(10):
        try: im = Image.open(SCREEN); im.load(); im.save(SHOTS / (name + ".png")); return im.convert("RGB")
        except Exception: time.sleep(0.1)
    raise SystemExit("no picture on the screen")
def near(a, b, tol=24): return all(abs(x - y) <= tol for x, y in zip(a, b))
def ok(cond, what):
    print(("ok    " if cond else "FAIL  ") + what)
    if not cond: ok.bad += 1
ok.bad = 0
def wait(fn, s=8):
    end = time.time() + s
    while time.time() < end:
        try:
            if fn(): return True
        except Exception: pass
        time.sleep(0.15)
    return False

class Cube:
    def __init__(self): self.start()
    def start(self):
        self.log = open(T / "log", "ab")
        self.p = subprocess.Popen([EXE, "-s", "9000", "-L", "3048", "-S", "0", "-P", str(T / "fs")], env={**os.environ, "OPENCUBE_SCREEN": str(SCREEN)}, stdin=subprocess.DEVNULL, stdout=self.log, stderr=self.log)
        if not wait(lambda: call("/api/state")[0] in (200, 401), 15): print(open(T / "log", errors="replace").read()[-3000:]); raise SystemExit("the firmware did not start")
    def stop(self): self.p.terminate(); self.p.wait()

# A disk as the factory firmware leaves it: WiFi details and pictures
src = T / "stock"; (src / "image").mkdir(parents=True)
(src / "config.json").write_text(json.dumps({"a": "Factory WiFi", "p": "secret-wifi"}))
im = Image.new("RGB", (240, 240), (255, 0, 0)); ImageDraw.Draw(im).rectangle((120, 0, 239, 239), fill=(0, 0, 255)); im.save(src / "image/a.jpg", quality=95)
Image.new("RGB", (480, 320), (0, 200, 0)).save(src / "image/big.jpg", quality=90)
frames = [Image.new("RGB", (80, 80), c) for c in ((255, 255, 0), (0, 255, 255))]
frames[0].save(src / "image/c.gif", save_all=True, append_images=frames[1:], duration=400, loop=0)
(src / "image/broken.jpg").write_bytes(b"not a picture")
subprocess.run([os.environ["MKLITTLEFS"], "-c", src, "-p", "256", "-b", "8192", "-s", str(3048 * 1024), T / "img"], check=True, stdout=subprocess.DEVNULL)
(T / "fs").mkdir(); shutil.copy(T / "img", T / "fs" / (EXE.name + "-littlefs3048KB"))

threading.Thread(target=http.server.HTTPServer(("127.0.0.1", 9180), Weather).serve_forever, daemon=True).start()
broker = Broker(); broker.start()
cube = Cube()
try:
    st = call("/api/state")[1]
    ok(st["config"]["ssid"] == "Factory WiFi", "adopts the WiFi network saved by the factory firmware")
    ok("secret-wifi" not in json.dumps(st) and "wifiPass" not in st["config"], "never reports the WiFi password")
    ok({f["name"] for f in call("/api/files")[1]["files"]} == {"a.jpg", "big.jpg", "c.gif", "broken.jpg"}, "sees the pictures already on the cube")
    import gzip
    ok(b"OpenCube" in gzip.decompress(call("/", raw=True)[1]), "serves the settings page")

    ok(call("/api/config", {"city": "Tromsø", "lat": 69.65, "lon": 18.96})[0] == 200, "saves a location")
    ok(wait(lambda: call("/api/state")[1]["status"].get("temp") == -3.4), "fetches the weather")
    ok(any("latitude=69.65" in c for c in wx_calls), "asks for the right place")
    time.sleep(.5); s = call("/api/state")[1]["status"]
    want = time.strftime("%Y-%m-%d %H:%M", time.gmtime(time.time() + 7200))
    ok(s.get("time") in (want, time.strftime("%Y-%m-%d %H:%M", time.gmtime(time.time() + 7140))), f"uses the location's UTC offset ({s.get('time')})")
    ok(wait(lambda: any("air-quality" in c for c in wx_calls)), "fetches air quality")
    time.sleep(5)
    for f in ("weather", "clock", "forecast", "sky", "timer", "values"):
        ok(call("/api/face", {"face": f})[0] == 200 and screen(f).getbbox() is not None, f"draws the {f} screen")
    ok(call("/api/face", {"face": "nope"})[0] == 400, "rejects an unknown screen")

    call("/api/show", {"name": "a.jpg"}); p = screen("photo")
    ok(near(p.getpixel((40, 120)), (255, 0, 0)) and near(p.getpixel((200, 120)), (0, 0, 255)), "shows a JPEG with the right colours and position")
    call("/api/show", {"name": "big.jpg"}); p = screen("photo_big")
    ok(near(p.getpixel((120, 120)), (0, 200, 0)) and near(p.getpixel((120, 10)), (0, 0, 0)), "scales down and centres an oversized JPEG")
    call("/api/show", {"name": "c.gif"}); seen = {screen("gif").getpixel((120, 120)) for _ in range(5)}
    ok(any(near(c, (255, 255, 0)) for c in seen) and any(near(c, (0, 255, 255)) for c in seen), "plays a GIF")
    call("/api/show", {"name": "broken.jpg"}); screen("broken"); ok(call("/api/state")[0] == 200, "survives a broken picture")

    call("/api/notify", {"title": "Hello", "text": "World", "color": "#00ff00", "seconds": 2}); p = screen("notice")
    ok(near(p.getpixel((120, 4)), (0, 255, 0)), "shows a message"); time.sleep(2)
    ok(not near(screen("after_notice").getpixel((120, 4)), (0, 255, 0)), "removes the message again")
    ok(call("/api/notify", {})[0] == 400, "rejects an empty message")

    call("/api/timer", {"action": "start", "seconds": 1}); time.sleep(1.3)
    a, b = [screen(f"ring{i}").getpixel((5, 5)) for i in range(2)]; seen = {a, b} | {screen("ring").getpixel((5, 5)) for _ in range(3)}
    ok(len(seen) > 1, "flashes when a timer ends"); call("/api/timer", {"action": "dismiss"})
    ok(call("/api/timer", {"action": "explode"})[0] == 400, "rejects an unknown timer action")

    call("/api/config", {"flip": True, "face": "clock"}); f1 = screen("flipped"); call("/api/config", {"flip": False}); ok(f1.getbbox() is not None, "draws upside down")
    before = call("/api/state")[1]["config"]
    for bad in ({"bright": 9999, "nightFrom": -5, "rotate": 1, "lat": 900, "lon": 1, "dateFmt": "x", "color": "red", "name": "!!!", "alarms": [1, "x", {"at": 99999}, {}, {}]}, [], 5, {"city": "é" * 500}):
        call("/api/config", bad)
    c = call("/api/state")[1]["config"]
    ok(c["bright"] == 100 and c["nightFrom"] == 0 and c["rotate"] == 5 and abs(c["lat"] - before["lat"]) < .001 and c["color"] == before["color"] and c["name"] == "opencube" and c["city"] == "é" * 15, "limits bad settings instead of storing them")
    ok(call("/api/config", b"{oops")[0] == 400, "rejects broken JSON")
    call("/api/config", {"rotate": 0, "city": "Tromsø", "bright": 80})

    ok(call("/api/reboot", {}, headers={})[0] == 403 and upload("/api/image", "x.jpg", b"1", {}) == 403, "refuses changes from other websites")
    ok(upload("/api/image", "new.gif", (src / "image/c.gif").read_bytes()) == 200 and call("/api/image?name=new.gif", raw=True)[1] == (src / "image/c.gif").read_bytes(), "stores an uploaded picture intact")
    ok(upload("/api/image", "evil.html", b"<script>") == 400 and upload("/api/image", "../cube.json", b"x") == 400, "refuses other file types and paths")
    ok(call("/api/image?name=..%2Fcube.json", raw=True)[0] == 404 and call("/api/image?name=..%2Fcube.json", method="DELETE")[0] == 400, "does not expose files outside the picture folder")
    ok(call("/api/image?name=new.gif", method="DELETE")[0] == 200 and call("/api/image?name=new.gif", raw=True)[0] == 404, "deletes a picture")
    ok(upload("/api/image", "huge.jpg", b"\xff" * 3300000) == 400 and "huge.jpg" not in str(call("/api/files")), "cleans up when space runs out")
    ok(upload("/api/update", "fw.bin", b"not firmware" * 1000) == 400 and call("/api/state")[0] == 200, "refuses a file that is not firmware")

    call("/api/config", {"mqttHost": "127.0.0.1", "mqttPort": 9188, "mqttUser": "u", "mqttPass": "pw-mqtt"})
    ok(wait(lambda: broker.got.get("opencube/status") == "online"), "connects to MQTT"); ok(b"pw-mqtt" in broker.auth, "signs in to MQTT")
    ok(wait(lambda: "opencube/state" in broker.got) and wait(lambda: sum(k.startswith("homeassistant/") for k in broker.got) == 3), "announces itself to Home Assistant")
    ok(all(json.loads(v) for k, v in broker.got.items() if k.startswith("homeassistant/")), "sends valid discovery data")
    broker.send("opencube/cmd/face", "values"); broker.send("opencube/cmd/values", '[{"label":"Power","value":3.2,"unit":"kW"},{"label":"Door","value":"Open","color":"#ff0000"}]'); broker.send("opencube/cmd/brightness", "33")
    ok(wait(lambda: json.loads(broker.got["opencube/state"]) == {"face": "values", "brightness": 33, "timer": "idle"}), "obeys MQTT commands and reports back"); screen("mqtt_values")
    broker.send("opencube/cmd/notify", "Plain text"); screen("mqtt_notice"); broker.send("opencube/cmd/values", "{bad"); broker.send("opencube/cmd/timer", "[]")
    ok(call("/api/state")[0] == 200, "ignores bad MQTT messages")

    call("/api/config", {"adminPass": "hunter2-long"})
    good = {"X-OpenCube": "1", "Authorization": "Basic " + base64.b64encode(b"admin:hunter2-long").decode()}
    ok(all(call(p, raw=True)[0] == 401 for p in ("/", "/api/state", "/api/files", "/api/image?name=a.jpg", "/api/scan")) and call("/api/config", {"adminPass": ""})[0] == 401 and upload("/api/update", "f.bin", b"\xe9" * 100) == 401, "locks every page once a password is set")
    ok(call("/api/state", headers=good)[0] == 200 and "hunter2" not in str(call("/api/state", headers=good)), "lets the owner in without revealing the password")

    cube.stop(); cube.start()
    s = call("/api/state", headers=good)
    ok(s[0] == 200 and s[1]["config"]["city"] == "Tromsø" and s[1]["config"]["ssid"] == "Factory WiFi", "keeps settings across a restart")
    for _ in range(2): cube.stop(); cube.start()
    s = call("/api/state")
    ok(s[0] == 200 and s[1]["status"]["recovery"], "three quick power cuts open recovery without the password")
    ok(screen("setup").getbbox() is not None, "shows the setup instructions")
    ok(cube.p.poll() is None, "still running at the end")
finally:
    cube.p.kill()
    if ok.bad: print(open(T / "log", errors="replace").read()[-2500:])
print("FAILED: %d" % ok.bad if ok.bad else "all passed"); sys.exit(bool(ok.bad))
