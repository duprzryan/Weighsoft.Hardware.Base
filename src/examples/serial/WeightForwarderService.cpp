#include <examples/serial/WeightForwarderService.h>

#include <AsyncMqttClient.h>
#include <functional>

#if defined(ESP32)
#include <WiFi.h>
#include <WiFiClient.h>
#elif defined(ESP8266)
#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#endif

namespace {

String jsonEscapeForPayload(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s.charAt(i);
    if (c == '\\' || c == '"') {
      o += '\\';
      o += c;
    } else if (c == '\n') {
      o += "\\n";
    } else if (c == '\r') {
      // skip
    } else {
      o += c;
    }
  }
  return o;
}

String normalizeProtocol(const String& in) {
  String p = in;
  p.trim();
  p.toLowerCase();
  if (p.length() == 0 || p == "off") {
    return "off";
  }
  if (p == "http" || p == "https") {
    return "http";
  }
  if (p == "websocket" || p == "ws" || p == "wss") {
    return "websocket";
  }
  if (p == "mqtt") {
    return "mqtt";
  }
  return "off";
}

/** Minimal http://host[:port]/path parser; returns false on unsupported scheme. */
bool parseHttpUrl(const String& url, String& host, uint16_t& port, String& path) {
  String u = url;
  u.trim();
  if (u.startsWith("http://")) {
    u = u.substring(7);
  } else if (u.startsWith("https://")) {
    return false;
  }
  int slash = u.indexOf('/');
  String hostPort = slash >= 0 ? u.substring(0, slash) : u;
  path = slash >= 0 ? u.substring(slash) : "/";
  if (path.length() == 0) {
    path = "/";
  }
  int colon = hostPort.indexOf(':');
  if (colon >= 0) {
    host = hostPort.substring(0, colon);
    port = (uint16_t)hostPort.substring(colon + 1).toInt();
    if (port == 0) {
      port = 80;
    }
  } else {
    host = hostPort;
    port = 80;
  }
  return host.length() > 0;
}

bool httpPostJson(const String& url, const String& jsonBody, uint16_t timeoutMs, String& errOut) {
  String host;
  uint16_t port = 80;
  String path;
  if (!parseHttpUrl(url, host, port, path)) {
    errOut = "HTTP: only http:// URLs supported (no https in this build)";
    return false;
  }

  WiFiClient client;
  client.setTimeout(timeoutMs);
  if (!client.connect(host.c_str(), port)) {
    errOut = "HTTP: connect failed";
    return false;
  }

  String req = String("POST ") + path + " HTTP/1.1\r\nHost: " + host + "\r\n";
  req += "Content-Type: application/json\r\nConnection: close\r\n";
  req += "Content-Length: " + String(jsonBody.length()) + "\r\n\r\n";
  req += jsonBody;

  client.print(req);

  unsigned long start = millis();
  while (client.connected() && !client.available() && (millis() - start) < timeoutMs) {
    delay(2);
  }

  String statusLine;
  while (client.available()) {
    char c = (char)client.read();
    if (c == '\n') {
      break;
    }
    if (c != '\r') {
      statusLine += c;
    }
  }
  client.stop();

  statusLine.trim();
  if (statusLine.length() == 0) {
    errOut = "HTTP: empty response";
    return false;
  }
  if (statusLine.startsWith("HTTP/1.") && statusLine.indexOf(" 2") > 0) {
    return true;
  }
  errOut = "HTTP: " + statusLine;
  return false;
}

}  // namespace

void WeightForwarderState::readConfig(WeightForwarderState& state, JsonObject& root) {
  root["forward_enabled"] = state.forwardEnabled;
  root["forward_protocol"] = state.forwardProtocol.length() ? state.forwardProtocol : String("off");
  root["forward_http_url"] = state.forwardHttpUrl;
  root["forward_ws_host"] = state.forwardWsHost;
  root["forward_ws_port"] = state.forwardWsPort;
  root["forward_ws_path"] = state.forwardWsPath.length() ? state.forwardWsPath : String("/");
  root["forward_ws_ssl"] = state.forwardWsSsl;
  root["forward_mqtt_topic"] = state.forwardMqttTopic;
  root["forward_min_interval_ms"] = state.forwardMinIntervalMs;
}

StateUpdateResult WeightForwarderState::update(JsonObject& root, WeightForwarderState& state) {
  bool changed = false;

  if (!root["forward_enabled"].isNull()) {
    bool v = root["forward_enabled"].as<bool>();
    if (state.forwardEnabled != v) {
      state.forwardEnabled = v;
      changed = true;
    }
  }

  if (!root["forward_protocol"].isNull()) {
    String p = normalizeProtocol(root["forward_protocol"].as<String>());
    if (state.forwardProtocol != p) {
      state.forwardProtocol = p;
      changed = true;
    }
  }

  if (!root["forward_http_url"].isNull()) {
    String u = root["forward_http_url"].as<String>();
    if (state.forwardHttpUrl != u) {
      state.forwardHttpUrl = u;
      changed = true;
    }
  }

  if (!root["forward_ws_host"].isNull()) {
    String h = root["forward_ws_host"].as<String>();
    if (state.forwardWsHost != h) {
      state.forwardWsHost = h;
      changed = true;
    }
  }

  if (!root["forward_ws_port"].isNull()) {
    uint16_t port = root["forward_ws_port"].as<uint16_t>();
    if (port == 0) {
      port = 80;
    }
    if (state.forwardWsPort != port) {
      state.forwardWsPort = port;
      changed = true;
    }
  }

  if (!root["forward_ws_path"].isNull()) {
    String path = root["forward_ws_path"].as<String>();
    if (path.length() == 0) {
      path = "/";
    }
    if (state.forwardWsPath != path) {
      state.forwardWsPath = path;
      changed = true;
    }
  }

  if (!root["forward_ws_ssl"].isNull()) {
    bool ssl = root["forward_ws_ssl"].as<bool>();
    if (state.forwardWsSsl != ssl) {
      state.forwardWsSsl = ssl;
      changed = true;
    }
  }

  if (!root["forward_mqtt_topic"].isNull()) {
    String t = root["forward_mqtt_topic"].as<String>();
    if (state.forwardMqttTopic != t) {
      state.forwardMqttTopic = t;
      changed = true;
    }
  }

  if (!root["forward_min_interval_ms"].isNull()) {
    uint32_t ms = root["forward_min_interval_ms"].as<uint32_t>();
    if (state.forwardMinIntervalMs != ms) {
      state.forwardMinIntervalMs = ms;
      changed = true;
    }
  }

  return changed ? StateUpdateResult::CHANGED : StateUpdateResult::UNCHANGED;
}

WeightForwarderService::WeightForwarderService(SerialService* serialService,
                                             AsyncWebServer* server,
                                             SecurityManager* securityManager,
                                             AsyncMqttClient* mqttClient,
                                             FS* fs) :
    _serialService(serialService),
    _mqttClient(mqttClient),
    _httpEndpoint([this](WeightForwarderState& s, JsonObject& root) { readStateForEndpoint(s, root); },
                  WeightForwarderState::update,
                  this,
                  server,
                  WEIGHT_FORWARDER_ENDPOINT_PATH,
                  securityManager,
                  AuthenticationPredicates::IS_AUTHENTICATED),
    _fsPersistence(
        [](WeightForwarderState& s, JsonObject& root) { WeightForwarderState::readConfig(s, root); },
        WeightForwarderState::update,
        this,
        fs,
        WEIGHT_FORWARDER_CONFIG_FILE) {
  _wsClient.onEvent(std::bind(&WeightForwarderService::onWsClientEvent,
                              this,
                              std::placeholders::_1,
                              std::placeholders::_2,
                              std::placeholders::_3));
}

void WeightForwarderService::readStateForEndpoint(WeightForwarderState& state, JsonObject& root) {
  WeightForwarderState::readConfig(state, root);
  root["forward_ok_count"] = _forwardOkCount;
  root["forward_last_error"] = _forwardLastError;
}

void WeightForwarderService::onWsClientEvent(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_ERROR:
      Serial.printf("[WeightForwarder] WebSocket client error (len=%u)\n", (unsigned)length);
      break;
    case WStype_CONNECTED:
      Serial.println(F("[WeightForwarder] WebSocket forwarder connected"));
      break;
    case WStype_DISCONNECTED:
      Serial.println(F("[WeightForwarder] WebSocket forwarder disconnected"));
      break;
    default:
      break;
  }
}

void WeightForwarderService::begin() {
  _fsPersistence.readFromFS();
  if (_state.forwardProtocol.length() == 0) {
    _state.forwardProtocol = "off";
  } else {
    _state.forwardProtocol = normalizeProtocol(_state.forwardProtocol);
  }
  if (_state.forwardWsPath.length() == 0) {
    _state.forwardWsPath = "/";
  }

  _serialService->addUpdateHandler(
      [this](const String& originId) { onSerialServiceUpdated(originId); }, false);

  addUpdateHandler([this](const String& /*originId*/) { onForwardSettingsChanged(); }, false);

  applyWebSocketConnection();
  Serial.println(F("[WeightForwarder] Service started"));
}

void WeightForwarderService::onSerialServiceUpdated(const String& originId) {
  if (originId != "uart") {
    return;
  }
  String line;
  _serialService->read([&](SerialState& s) { line = s.lastLine; });
  forwardLine(line);
}

void WeightForwarderService::onForwardSettingsChanged() {
  applyWebSocketConnection();
}

void WeightForwarderService::disconnectWebSocket() {
  if (_wsClient.isConnected()) {
    _wsClient.disconnect();
  }
}

void WeightForwarderService::applyWebSocketConnection() {
  disconnectWebSocket();
  WeightForwarderState cfg = _state;
  if (!cfg.forwardEnabled || cfg.forwardProtocol != "websocket") {
    return;
  }
  if (cfg.forwardWsHost.length() == 0) {
    _forwardLastError = "WebSocket: empty host";
    return;
  }

  String path = cfg.forwardWsPath;
  if (!path.startsWith("/")) {
    path = "/" + path;
  }

  _wsClient.setReconnectInterval(5000);
  _wsClient.setExtraHeaders("Origin: http://weighsoft-serial.local\r\n");

#if defined(ESP32)
  if (cfg.forwardWsSsl) {
    _wsClient.beginSSL(cfg.forwardWsHost.c_str(), cfg.forwardWsPort, path.c_str(), "", "");
  } else {
    _wsClient.begin(cfg.forwardWsHost.c_str(), cfg.forwardWsPort, path.c_str(), "");
  }
#else
  if (cfg.forwardWsSsl) {
    _forwardLastError = "WebSocket SSL not supported on ESP8266 build";
    return;
  }
  _wsClient.begin(cfg.forwardWsHost.c_str(), cfg.forwardWsPort, path.c_str(), "");
#endif

  Serial.printf("[WeightForwarder] WS client -> %s://%s:%u%s\n",
                cfg.forwardWsSsl ? "wss" : "ws",
                cfg.forwardWsHost.c_str(),
                (unsigned)cfg.forwardWsPort,
                path.c_str());
}

String WeightForwarderService::buildForwardJson(const String& lastLine) {
  return String("{\"last_line\":\"") + jsonEscapeForPayload(lastLine) + "\"}";
}

void WeightForwarderService::forwardHttp(const String& jsonBody) {
  WeightForwarderState cfg = _state;
  if (cfg.forwardHttpUrl.length() == 0) {
    _forwardLastError = "HTTP: empty URL";
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    _forwardLastError = "HTTP: WiFi not connected";
    return;
  }

  String err;
  if (httpPostJson(cfg.forwardHttpUrl, jsonBody, 8000, err)) {
    _forwardOkCount++;
    _forwardLastError = "";
  } else {
    _forwardLastError = err;
  }
}

void WeightForwarderService::forwardMqtt(const String& jsonBody) {
  WeightForwarderState cfg = _state;
  if (cfg.forwardMqttTopic.length() == 0) {
    _forwardLastError = "MQTT: empty topic";
    return;
  }
  if (!_mqttClient->connected()) {
    _forwardLastError = "MQTT: broker not connected";
    return;
  }
  const bool ok =
      _mqttClient->publish(cfg.forwardMqttTopic.c_str(), 0, false, jsonBody.c_str(), jsonBody.length());
  if (!ok) {
    _forwardLastError = "MQTT: publish failed";
    return;
  }
  _forwardOkCount++;
  _forwardLastError = "";
}

void WeightForwarderService::forwardWebSocket(const String& jsonBody) {
  if (!_wsClient.isConnected()) {
    _forwardLastError = "WebSocket: not connected";
    applyWebSocketConnection();
    return;
  }
  String mutablePayload = jsonBody;
  _wsClient.sendTXT(mutablePayload);
  _forwardOkCount++;
  _forwardLastError = "";
}

void WeightForwarderService::forwardLine(const String& line) {
  WeightForwarderState cfg = _state;
  if (!cfg.forwardEnabled) {
    return;
  }
  const String protocol = normalizeProtocol(cfg.forwardProtocol);
  if (protocol == "off") {
    return;
  }
  if (line.length() == 0) {
    return;
  }

  const unsigned long now = millis();
  if (cfg.forwardMinIntervalMs > 0 && (now - _lastForwardAt) < cfg.forwardMinIntervalMs) {
    return;
  }
  _lastForwardAt = now;

  const String body = buildForwardJson(line);

  if (protocol == "http") {
    forwardHttp(body);
  } else if (protocol == "mqtt") {
    forwardMqtt(body);
  } else if (protocol == "websocket") {
    forwardWebSocket(body);
  }
}

void WeightForwarderService::loop() {
  WeightForwarderState cfg = _state;
  if (cfg.forwardEnabled && cfg.forwardProtocol == "websocket") {
    _wsClient.loop();
  }
}
