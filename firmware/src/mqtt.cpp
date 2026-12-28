#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include "app.h"

namespace mqtt {
static WiFiClient net;
static PubSubClient client(net);
static uint32_t tryAt = 0, stateAt = 0;
static String lastState;

static String id() { return "opencube-" + String(ESP.getChipId(), HEX); }

static void onMessage(char *topic, uint8_t *data, unsigned len) {
  const char *cmd = strrchr(topic, '/');
  if (!cmd) return;
  cmd++;
  String body;
  body.concat(reinterpret_cast<char *>(data), len);
  JsonDocument d;
  bool json = !deserializeJson(d, body);
  if (!strcmp(cmd, "notify")) {
    if (!json || !d.is<JsonObject>()) { d.clear(); d["text"] = body; }  // plain text works too
    cmdNotify(d.as<JsonObjectConst>());
  } else if (!strcmp(cmd, "face")) cmdFace(body.c_str());
  else if (!strcmp(cmd, "brightness")) { if (json && d.is<int>()) cmdBright(d.as<int>()); }
  else if (!strcmp(cmd, "values")) { if (json) cmdValues(d.as<JsonArrayConst>()); }
  else if (!strcmp(cmd, "timer")) { if (json) cmdTimer(d.as<JsonObjectConst>()); }
}

static void discover(const char *kind, const char *key, const char *name, JsonDocument &d) {
  String base = cfg.name, i = id();
  d["name"] = name; d["unique_id"] = i + "-" + key; d["command_topic"] = base + "/cmd/" + key;
  d["availability_topic"] = base + "/status";
  JsonObject dev = d["device"].to<JsonObject>();
  dev["identifiers"][0] = i; dev["name"] = cfg.name; dev["model"] = "HelloCubic-Lite (OpenCube)"; dev["sw_version"] = VERSION;
  String s; serializeJson(d, s);
  client.publish(("homeassistant/" + String(kind) + "/" + i + "/" + key + "/config").c_str(), s.c_str(), true);
}

static void connect() {
  client.setServer(cfg.mqttHost, cfg.mqttPort);
  client.setCallback(onMessage);
  client.setBufferSize(1024);
  client.setSocketTimeout(3);
  net.setTimeout(3000);
  String st = String(cfg.name) + "/status";
  const char *user = cfg.mqttUser[0] ? cfg.mqttUser : nullptr;
  if (!client.connect(id().c_str(), user, user ? cfg.mqttPass : nullptr, st.c_str(), 0, true, "offline")) return;
  client.publish(st.c_str(), "online", true);
  client.subscribe((String(cfg.name) + "/cmd/#").c_str());
  lastState = "";
  String state = String(cfg.name) + "/state";
  { JsonDocument d; d["state_topic"] = state; d["value_template"] = "{{ value_json.face }}";
    for (auto f : FACE_NAMES) d["options"].add(f);
    discover("select", "face", "Face", d); }
  { JsonDocument d; d["state_topic"] = state; d["value_template"] = "{{ value_json.brightness }}"; d["min"] = 0; d["max"] = 100; d["unit_of_measurement"] = "%";
    discover("number", "brightness", "Brightness", d); }
  { JsonDocument d; discover("notify", "notify", "Message", d); }
}

bool connected() { return client.connected(); }
void restart() { if (client.connected()) client.disconnect(); tryAt = 0; }

void loop() {
  if (!cfg.mqttHost[0] || WiFi.status() != WL_CONNECTED) return;
  uint32_t now = millis();
  if (!client.connected()) {
    if (tryAt && int32_t(now - tryAt) < 0) return;
    connect();
    tryAt = (millis() + 60000) | 1;           // a dead broker costs at most a short pause a minute
    return;
  }
  client.loop();
  if (now - stateAt > 1000) {
    stateAt = now;
    static const char *const T[] = {"idle", "running", "paused", "done"};
    String s = "{\"face\":\"" + String(FACE_NAMES[faceNow()]) + "\",\"brightness\":" + brightNow() + ",\"timer\":\"" + T[model.timer.mode] + "\"}";
    if (s != lastState && client.publish((String(cfg.name) + "/state").c_str(), s.c_str(), true)) lastState = s;
  }
}
}
