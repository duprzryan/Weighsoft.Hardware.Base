#include <examples/display/DisplayService.h>
#include <cmath>
#include <cstdlib>
#include <cctype>
#include <functional>
#if defined(ESP32)
#include <HTTPClient.h>
#include <WiFi.h>
#elif defined(ESP8266)
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#endif
#include <ESPFS.h>
#if !defined(DISPLAY_LCD_PARALLEL)
#include <Wire.h>
#endif

namespace {

/** HD44780 ROM A02: printable ASCII only; drop UTF-8 / control bytes that show as junk. */
String sanitizeForHd44780(const String& in) {
  String out;
  out.reserve(in.length() + 4);
  for (unsigned i = 0; i < in.length(); ++i) {
    unsigned char c = static_cast<unsigned char>(in.charAt(i));
    out += (c >= 32 && c <= 126) ? static_cast<char>(c) : ' ';
  }
  return out;
}

bool assignLineFieldFromVariant(JsonVariant v, String& out) {
  if (v.isNull()) {
    return false;
  }
  if (v.is<const char*>()) {
    const char* p = v.as<const char*>();
    if (p && p[0]) {
      out = p;
      return true;
    }
  }
  if (v.is<double>() || v.is<long>() || v.is<int>()) {
    out = v.as<String>();
    return out.length() > 0;
  }
  if (v.is<String>()) {
    out = v.as<String>();
    return out.length() > 0;
  }
  return false;
}

void tryAssignLastLineFromObject(JsonObject obj, String& lastLine) {
  static const char* kKeys[] = {"last_line", "lastLine", "line", "weight", "text", "message", "value", "raw", "buffer"};
  for (const char* key : kKeys) {
    if (assignLineFieldFromVariant(obj[key], lastLine)) {
      return;
    }
  }
}

// Serial bridge may send plain text, {"last_line":"..."}, esp8266-react style {"type":"payload","payload":{...}}, etc.
String parseLastLineFromBridgePayload(const void* ptr, size_t length) {
  const uint8_t* buf = static_cast<const uint8_t*>(ptr);
  if (!buf || length == 0) {
    return String();
  }
  DynamicJsonDocument doc(768);
  DeserializationError err = deserializeJson(doc, buf, length);
  String lastLine;
  if (!err) {
    if (doc.is<const char*>()) {
      lastLine = doc.as<String>();
    } else if (doc.is<String>()) {
      lastLine = doc.as<String>();
    } else if (doc.is<JsonObject>()) {
      JsonObject root = doc.as<JsonObject>();
      tryAssignLastLineFromObject(root, lastLine);
      if (lastLine.length() == 0) {
        JsonVariant payload = root["payload"];
        if (payload.is<JsonObject>()) {
          tryAssignLastLineFromObject(payload.as<JsonObject>(), lastLine);
        }
      }
      if (lastLine.length() == 0) {
        JsonVariant data = root["data"];
        if (data.is<JsonObject>()) {
          tryAssignLastLineFromObject(data.as<JsonObject>(), lastLine);
        }
      }
      if (lastLine.length() == 0) {
        JsonVariant pv = root["payload"];
        if (!pv.isNull() && !pv.is<JsonObject>()) {
          assignLineFieldFromVariant(pv, lastLine);
        }
      }
    }
  }
  if (lastLine.length() == 0) {
    lastLine.reserve(length);
    for (size_t i = 0; i < length; i++) {
      lastLine += static_cast<char>(buf[i]);
    }
    lastLine.trim();
  }
  return lastLine;
}

bool fetchSerialAccessToken(const String& host, uint16_t port, String& outToken) {
#if !defined(ESP32) && !defined(ESP8266)
  (void)host;
  (void)port;
  outToken = "";
  return false;
#else
  outToken = "";
  if (!WiFi.isConnected()) {
    return false;
  }

  String url = "http://" + host + ":" + String(port) + "/rest/signIn";
  HTTPClient http;
#if defined(ESP32)
  WiFiClient client;
  if (!http.begin(client, url)) {
    return false;
  }
#else
  if (!http.begin(url)) {
    return false;
  }
#endif
  http.addHeader("Content-Type", "application/json");
  int statusCode = http.POST("{\"username\":\"admin\",\"password\":\"admin\"}");
  if (statusCode != HTTP_CODE_OK) {
    http.end();
    return false;
  }

  String body = http.getString();
  http.end();

  DynamicJsonDocument doc(384);
  DeserializationError err = deserializeJson(doc, body);
  if (err || !doc.is<JsonObject>()) {
    return false;
  }

  String token = doc["access_token"] | "";
  token.trim();
  if (token.length() == 0) {
    return false;
  }
  outToken = token;
  return true;
#endif
}

bool fetchSerialLastLine(const String& host, uint16_t port, const String& accessToken, String& outLastLine) {
#if !defined(ESP32) && !defined(ESP8266)
  (void)host;
  (void)port;
  (void)accessToken;
  outLastLine = "";
  return false;
#else
  outLastLine = "";
  if (!WiFi.isConnected()) {
    return false;
  }

  String url = "http://" + host + ":" + String(port) + "/rest/serial?access_token=" + accessToken;
  HTTPClient http;
#if defined(ESP32)
  WiFiClient client;
  if (!http.begin(client, url)) {
    return false;
  }
#else
  if (!http.begin(url)) {
    return false;
  }
#endif
  int statusCode = http.GET();
  if (statusCode != HTTP_CODE_OK) {
    http.end();
    return false;
  }
  String body = http.getString();
  http.end();
  outLastLine = parseLastLineFromBridgePayload(body.c_str(), body.length());
  outLastLine.trim();
  return outLastLine.length() > 0;
#endif
}

}  // namespace

DisplayService::DisplayService(AsyncWebServer* server,
                                     SecurityManager* securityManager,
                                     AsyncMqttClient* mqttClient
#if FT_ENABLED(FT_BLE)
                                     ,BLEServer* bleServer
#endif
                                     ) :
    _httpEndpoint(DisplayState::read,
                  DisplayState::update,
                  this,
                  server,
                  DISPLAY_ENDPOINT_PATH,
                  securityManager,
                  AuthenticationPredicates::NONE_REQUIRED,
                  AuthenticationPredicates::IS_AUTHENTICATED),
    _fsPersistence(DisplayState::read, DisplayState::update, this, &ESPFS, "/config/display.json"),
    _mqttPubSub(DisplayState::read, DisplayState::update, this, mqttClient),
    _webSocket(DisplayState::read,
               DisplayState::update,
               this,
               server,
               DISPLAY_SOCKET_PATH,
               securityManager,
               AuthenticationPredicates::IS_AUTHENTICATED),
    _mqttClient(mqttClient),
    _lcd(nullptr),
    _wsClient(nullptr)
#if FT_ENABLED(FT_BLE)
    ,_blePubSub(DisplayState::read, DisplayState::update, this, bleServer),
    _bleServer(bleServer),
    _bleService(nullptr),
    _bleCharacteristic(nullptr),
    _bleClient(nullptr),
    _bleRemoteChar(nullptr)
#endif
{
  #if FT_ENABLED(FT_BLE)
  _instance = this;
  #endif
  
  // Inline MQTT configuration using SettingValue placeholders
  // Single-layer pattern - no separate settings service needed
  _mqttBasePath = SettingValue::format("weighsoft/display/#{unique_id}");

  // configure MQTT callback
  _mqttClient->onConnect(std::bind(&DisplayService::configureMqtt, this));
  
  // Initialize WebSocket client for Serial bridge
  _wsClient = new WebSocketsClient();
  _wsClient->setReconnectInterval(5000);
  _wsClient->onEvent(std::bind(&DisplayService::onSerialWebSocketEvent,
                                this,
                                std::placeholders::_1,
                                std::placeholders::_2,
                                std::placeholders::_3));
  
  // Set up MQTT subscription callback for Serial bridge
  _mqttClient->onMessage([this](char* topic, char* payload,
      AsyncMqttClientMessageProperties properties, size_t len, size_t index, size_t total) {
    DisplayState state = _state;
    if (state.bridgeMode == "mqtt" && String(topic) == state.serialMqttTopic) {
      onSerialDataReceived(parseLastLineFromBridgePayload(payload, len), "mqtt");
    }
  });

  // Note: BLE will be configured via callback when BLE server is ready
  // This prevents initialization order issues

  // configure update handler to update LCD state for ALL channels
  // Origin tracking prevents feedback loops automatically
  addUpdateHandler([&](const String& originId) { onConfigUpdated(originId); }, false);
}

void DisplayService::begin() {
  // Default LCD lines until serial/bridge sends a parseable weight
  _state.line1 = "Weighsoft";
  _state.line2 = "Display ready";
  _state.i2cAddress = 0x27;
#if defined(DISPLAY_LCD_PCF8574_ALT_LAYOUT)
  _state.pcf8574AltLayout = true;
#else
  _state.pcf8574AltLayout = false;
#endif
  _state.backlight = true;
#if defined(DISPLAY_I2C_BACKLIGHT_ACTIVE_LOW)
  _state.backlightActiveLow = true;
#else
  _state.backlightActiveLow = false;
#endif

  // Initialize Serial bridge defaults
  _state.bridgeMode = "off";
  _state.serialDeviceIP = "";
  _state.serialDevicePort = 80;
  _state.serialMqttTopic = "";
  _state.serialBleServiceUuid = "";
  _state.serialBleCharUuid = "";
  _state.serialWsPath = "/ws/serial";
  _fsPersistence.readFromFS();

#if !defined(DISPLAY_LCD_PARALLEL) && (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32))
  Wire.setPins(DISPLAY_I2C_SDA, DISPLAY_I2C_SCL);
#if defined(ARDUINO_ARCH_ESP32)
  pinMode(DISPLAY_I2C_SDA, INPUT_PULLUP);
  pinMode(DISPLAY_I2C_SCL, INPUT_PULLUP);
#endif
  if (!Wire.begin(DISPLAY_I2C_SDA, DISPLAY_I2C_SCL, 50000UL)) {
    Serial.println(F("[Display] Wire.begin failed, check SDA/SCL wiring"));
  }
  Wire.setClock(50000UL);
  Serial.printf("[Display] I2C SDA=GPIO%u SCL=GPIO%u @50kHz\n",
                (unsigned)DISPLAY_I2C_SDA,
                (unsigned)DISPLAY_I2C_SCL);

  const uint8_t primary = _state.i2cAddress;
  const uint8_t alternate = (primary == 0x27) ? (uint8_t)0x3F : (uint8_t)0x27;
  Wire.beginTransmission(primary);
  bool primaryOk = (Wire.endTransmission() == 0);
  Wire.beginTransmission(alternate);
  bool altOk = (Wire.endTransmission() == 0);
  if (!primaryOk && altOk) {
    _state.i2cAddress = alternate;
    Serial.printf("[Display] Using alternate I2C address 0x%02X (0x%02X no ACK)\n", alternate, primary);
  } else if (primaryOk) {
    Serial.printf("[Display] I2C LCD at 0x%02X\n", primary);
  } else if (!primaryOk && !altOk) {
    Serial.println(F("[Display] No ACK at 0x27 or 0x3F"));
  }
  Serial.printf("[Display] PCF8574 layout: %s (toggle pcf8574_alt_layout via REST/UI if wrong)\n",
                _state.pcf8574AltLayout ? "ALT (D4-D7 on P0-P3)" : "default (YwRobot / FC-113)");
  Serial.printf("[Display] Backlight drive: %s (set backlight_active_low in UI if blue LED never turns on)\n",
                _state.backlightActiveLow ? "active-low" : "active-high");
  // Full 1–127 scan can stall boot for hundreds of ms; LCD address is already probed above.
#endif

#if defined(DISPLAY_LCD_PARALLEL)
  Serial.println(F("[Display] Parallel HD44780 (4-bit). NOT I2C."));
  Serial.println(F("[Display] Tie LCD pin 5 (R/W) to GND. Use the blue contrast pot for pin 3 (V0)."));
  Serial.printf("[Display] ESP32 GPIO: RS=%u E=%u D4=%u D5=%u D6=%u D7=%u\n",
                (unsigned)DISPLAY_PAR_RS,
                (unsigned)DISPLAY_PAR_EN,
                (unsigned)DISPLAY_PAR_D4,
                (unsigned)DISPLAY_PAR_D5,
                (unsigned)DISPLAY_PAR_D6,
                (unsigned)DISPLAY_PAR_D7);
  _lcd = new LiquidCrystal(DISPLAY_PAR_RS, DISPLAY_PAR_EN, DISPLAY_PAR_D4, DISPLAY_PAR_D5, DISPLAY_PAR_D6, DISPLAY_PAR_D7);
  _lcd->begin(16, 2);
#else
  _lcd = new LiquidCrystal_I2C(_state.i2cAddress, 16, 2, _state.pcf8574AltLayout, !_state.backlightActiveLow);
  _lcd->init();
  delay(120);
  _lcd->init();
  _lcd->backlight();
  _lastLcdI2cAddress = _state.i2cAddress;
  _lastLcdPcfAltLayout = _state.pcf8574AltLayout;
  _lastLcdBacklightActiveLow = _state.backlightActiveLow;
#endif

  handleBridgeModeChange();
  cacheBridgeConnectivitySettings();
  // Run I2C here in setup context; later updates render from loop() only (ESP32 async stack is not I2C-safe).
  renderLcdFromState();
}

bool DisplayService::isSerialWebSocketDisconnected() {
  DisplayState s = _state;
  if (s.bridgeMode != "websocket") {
    return false;
  }
  if (s.serialDeviceIP.isEmpty()) {
    return true;
  }
  return !_wsClient || !_wsClient->isConnected();
}

void DisplayService::loop() {
  if (_wsClient) {
    _wsClient->loop();
  }
  if (_lcdRenderPending) {
    _lcdRenderPending = false;
    renderLcdFromState();
  }
}

void DisplayService::onConfigUpdated(const String& originId) {
  if (_lcd == nullptr) {
    return;
  }
  if (originId.startsWith("bridge/")) {
    _lastPhysicalRow1.clear();
    _lastPhysicalRow2.clear();
  }
  if (didBridgeConnectivitySettingsChange()) {
    handleBridgeModeChange();
    cacheBridgeConnectivitySettings();
  }
  _lcdRenderPending = true;
}

void DisplayService::restoreIdleMarketingLines() {
  update(
      [](DisplayState& st) {
        if (st.line1 == "Weighsoft" && st.line2 == "Display ready") {
          return StateUpdateResult::UNCHANGED;
        }
        st.line1 = "Weighsoft";
        st.line2 = "Display ready";
        return StateUpdateResult::CHANGED;
      },
      "bridge_idle");
}

void DisplayService::renderLcdFromState() {
  if (_lcd == nullptr) {
    return;
  }

  DisplayState state = _state;

#if !defined(DISPLAY_LCD_PARALLEL)
  if (state.i2cAddress != _lastLcdI2cAddress || state.pcf8574AltLayout != _lastLcdPcfAltLayout ||
      state.backlightActiveLow != _lastLcdBacklightActiveLow) {
    delete _lcd;
    _lcd = new LiquidCrystal_I2C(state.i2cAddress, 16, 2, state.pcf8574AltLayout, !state.backlightActiveLow);
    _lcd->init();
    delay(120);
    _lcd->init();
    _lastLcdI2cAddress = state.i2cAddress;
    _lastLcdPcfAltLayout = state.pcf8574AltLayout;
    _lastLcdBacklightActiveLow = state.backlightActiveLow;
    _lastPhysicalRow1.clear();
    _lastPhysicalRow2.clear();
  }
#endif

  String combined = state.line1;
  combined.trim();
  String part2 = state.line2;
  part2.trim();
  if (part2.length() > 0) {
    if (combined.length() > 0) {
      combined += " ";
    }
    combined += part2;
  }

  String lcdRow1;
  String lcdRow2;
  String kgLine;
  const String idle1 = "Weighsoft";
  const String idle2 = "Display ready";
  String s1 = state.line1;
  s1.trim();
  String s2 = state.line2;
  s2.trim();
  const bool idleMarketing = (s1 == idle1 && s2 == idle2);
  if (idleMarketing) {
    lcdRow1 = formatCentered16(state.line1);
    lcdRow2 = formatCentered16(state.line2);
  } else if (tryExtractWeightInKgLine(combined, kgLine)) {
    lcdRow1 = formatCentered16(kgLine);
    lcdRow2 = formatCentered16("");
  } else {
    lcdRow1 = formatCentered16(state.line1);
    lcdRow2 = formatCentered16(state.line2);
  }

  lcdRow1 = sanitizeForHd44780(lcdRow1);
  lcdRow2 = sanitizeForHd44780(lcdRow2);
  // Rows are 16 characters from formatCentered16; overwrite in place instead of clear().
  // Frequent clear()+print on I2C backpacks can violate busy timing and clip the top row of line 1.
  while (lcdRow1.length() < 16) {
    lcdRow1 += ' ';
  }
  if (lcdRow1.length() > 16) {
    lcdRow1 = lcdRow1.substring(0, 16);
  }
  while (lcdRow2.length() < 16) {
    lcdRow2 += ' ';
  }
  if (lcdRow2.length() > 16) {
    lcdRow2 = lcdRow2.substring(0, 16);
  }

#if !defined(DISPLAY_LCD_PARALLEL)
  if (lcdRow1 == _lastPhysicalRow1 && lcdRow2 == _lastPhysicalRow2 && state.backlight == _lastPhysicalBacklight &&
      state.i2cAddress == _lastPhysicalI2cAddress && state.pcf8574AltLayout == _lastPhysicalPcfAlt &&
      state.backlightActiveLow == _lastPhysicalBacklightActiveLow) {
    return;
  }
#else
  if (lcdRow1 == _lastPhysicalRow1 && lcdRow2 == _lastPhysicalRow2 && state.backlight == _lastPhysicalBacklight) {
    return;
  }
#endif

#if !defined(DISPLAY_LCD_PARALLEL)
  if (state.backlight) {
    _lcd->backlight();
  } else {
    _lcd->noBacklight();
  }
#endif
  _lcd->setCursor(0, 0);
  _lcd->print(lcdRow1);
  _lcd->setCursor(0, 1);
  _lcd->print(lcdRow2);

  _lastPhysicalRow1 = lcdRow1;
  _lastPhysicalRow2 = lcdRow2;
  _lastPhysicalBacklight = state.backlight;
#if !defined(DISPLAY_LCD_PARALLEL)
  _lastPhysicalI2cAddress = state.i2cAddress;
  _lastPhysicalPcfAlt = state.pcf8574AltLayout;
  _lastPhysicalBacklightActiveLow = state.backlightActiveLow;
#endif

#if defined(DISPLAY_LCD_PARALLEL)
  (void)state.backlight;
#endif
}

void DisplayService::configureMqtt() {
  if (!_mqttClient->connected()) {
    return;
  }
  
  // Build topics from inline configuration
  String subTopic = _mqttBasePath + "/set";
  String pubTopic = _mqttBasePath + "/data";

  // Configure MqttPubSub topics
  _mqttPubSub.configureTopics(pubTopic, subTopic);

  // Restore serial-bridge subscription after broker reconnect (subscriptions are not persisted).
  DisplayState state = _state;
  if (state.bridgeMode == "mqtt" && state.serialMqttTopic.length() > 0) {
    _mqttClient->subscribe(state.serialMqttTopic.c_str(), 0);
    _currentMqttSub = state.serialMqttTopic;
    Serial.printf("[Display] MQTT bridge topic (re)subscribed: %s\n", state.serialMqttTopic.c_str());
    showBridgeConnectedPlaceholder("mqtt");
  }
}

#if FT_ENABLED(FT_BLE)
void DisplayService::configureBle() {
  if (_bleServer == nullptr) {
    Serial.println("[Display] BLE server not available, skipping BLE configuration");
    return;
  }
  
  Serial.println("[Display] Configuring BLE service...");
  
  // Create BLE service with inline UUID
  _bleService = _bleServer->createService(BLE_SERVICE_UUID);
  
  // Create BLE characteristic with inline UUID
  _bleCharacteristic = _bleService->createCharacteristic(
      BLE_CHAR_UUID,
      BLECharacteristic::PROPERTY_READ |
      BLECharacteristic::PROPERTY_WRITE |
      BLECharacteristic::PROPERTY_NOTIFY
  );
  
  // Configure BlePubSub to use this characteristic
  _blePubSub.configureCharacteristic(_bleCharacteristic);
  
  // Start the service
  _bleService->start();
  
  Serial.printf("[Display] BLE service configured - Service UUID: %s, Char UUID: %s\n", 
                BLE_SERVICE_UUID, BLE_CHAR_UUID);
}
#endif

// Serial bridge implementation

void DisplayService::showBridgeConnectedPlaceholder(const char* source) {
  String row1 = formatCentered16("--");
  String row2 = formatCentered16("");
  DisplayState cur;
  read([&](DisplayState& st) { cur = st; });
  String currentLine1 = cur.line1;
  String currentLine2 = cur.line2;
  currentLine1.trim();
  currentLine2.trim();
  const bool currentlyIdle = (currentLine1 == "Weighsoft" && currentLine2 == "Display ready");
  const bool currentlyEmpty = (currentLine1.length() == 0 && currentLine2.length() == 0);
  if (!currentlyIdle && !currentlyEmpty) {
    return;
  }
  if (cur.line1 == row1 && cur.line2 == row2) {
    return;
  }
  update(
      [row1, row2](DisplayState& st) {
        st.line1 = row1;
        st.line2 = row2;
        return StateUpdateResult::CHANGED;
      },
      String("bridge_open/") + source);
}

void DisplayService::applyBridgeLineToState(const String& trimmedLine, const String& originId) {
  if (trimmedLine.length() == 0) {
    return;
  }

  String kgDisplay;
  if (tryExtractWeightInKgLine(trimmedLine, kgDisplay)) {
    String row1 = formatCentered16(kgDisplay);
    String row2 = formatCentered16("");
    DisplayState cur;
    read([&](DisplayState& st) { cur = st; });
    if (cur.line1 == row1 && cur.line2 == row2) {
      return;
    }
    update(
        [row1, row2](DisplayState& st) {
          st.line1 = row1;
          st.line2 = row2;
          return StateUpdateResult::CHANGED;
        },
        originId);
    return;
  }

  String t = sanitizeForHd44780(trimmedLine);
  t.trim();
  if (t.length() == 0) {
    return;
  }
  String row1;
  String row2;
  if (t.length() <= 16) {
    row1 = formatCentered16(t);
    row2 = formatCentered16("");
  } else {
    row1 = formatCentered16(t.substring(0, 16));
    row2 = formatCentered16(t.substring(16, 32));
  }
  DisplayState cur2;
  read([&](DisplayState& st) { cur2 = st; });
  if (cur2.line1 == row1 && cur2.line2 == row2) {
    return;
  }
  update(
      [row1, row2](DisplayState& st) {
        st.line1 = row1;
        st.line2 = row2;
        return StateUpdateResult::CHANGED;
      },
      originId);
}

bool DisplayService::pullSerialSnapshotOnce() {
  DisplayState state = _state;
  if (state.serialDeviceIP.isEmpty()) {
    return false;
  }

  String accessToken;
  if (!fetchSerialAccessToken(state.serialDeviceIP, state.serialDevicePort, accessToken)) {
    return false;
  }

  String line;
  if (!fetchSerialLastLine(state.serialDeviceIP, state.serialDevicePort, accessToken, line)) {
    return false;
  }

  onSerialDataReceived(line, "websocket-snapshot");
  return true;
}

void DisplayService::onSerialDataReceived(const String& lastLine, const char* source) {
  Serial.printf("[Display] Received from %s: %s\n", source, lastLine.c_str());

  String trimmed = lastLine;
  trimmed.trim();
  if (trimmed.length() == 0) {
    return;
  }

  applyBridgeLineToState(trimmed, String("bridge/") + source);
}

String DisplayService::formatCentered16(const String& value) {
  String trimmed = value;
  trimmed.trim();
  if (trimmed.length() > 16) {
    trimmed = trimmed.substring(0, 16);
  }

  int leftPadding = (16 - (int)trimmed.length()) / 2;
  if (leftPadding < 0) {
    leftPadding = 0;
  }

  String out = "";
  while ((int)out.length() < leftPadding) {
    out += " ";
  }
  out += trimmed;
  while (out.length() < 16) {
    out += " ";
  }
  return out;
}

bool DisplayService::tryExtractWeightInKgLine(const String& raw, String& outDisplay) {
  String normalized = raw;
  normalized.replace(",", ".");
  normalized.toLowerCase();

  auto extractNumberBefore = [&](int endExclusive, double& outValue) -> bool {
    int i = endExclusive - 1;
    while (i >= 0 && std::isspace(static_cast<unsigned char>(normalized.charAt(i)))) {
      i--;
    }
    if (i < 0) {
      return false;
    }

    int end = i;
    while (i >= 0) {
      char c = normalized.charAt(i);
      if ((c >= '0' && c <= '9') || c == '.') {
        i--;
      } else {
        break;
      }
    }
    int start = i + 1;
    if (start > end) {
      return false;
    }

    int signPos = i;
    while (signPos >= 0 && std::isspace(static_cast<unsigned char>(normalized.charAt(signPos)))) {
      signPos--;
    }
    const bool hasSign =
        (signPos >= 0) && (normalized.charAt(signPos) == '+' || normalized.charAt(signPos) == '-');

    String numeric = normalized.substring(start, end + 1);
    numeric.trim();
    if (numeric.length() == 0) {
      return false;
    }

    String token = hasSign && normalized.charAt(signPos) == '-' ? ("-" + numeric) : numeric;
    outValue = strtod(token.c_str(), nullptr);
    return true;
  };

  auto extractLastNumberToken = [&](double& outValue) -> bool {
    for (int i = normalized.length() - 1; i >= 0; --i) {
      char c = normalized.charAt(i);
      if (c >= '0' && c <= '9') {
        int end = i;
        while (i >= 0) {
          char c2 = normalized.charAt(i);
          if ((c2 >= '0' && c2 <= '9') || c2 == '.') {
            i--;
          } else {
            break;
          }
        }
        int start = i + 1;
        String token = normalized.substring(start, end + 1);
        token.trim();
        if (token.length() > 0) {
          outValue = strtod(token.c_str(), nullptr);
          return true;
        }
      }
    }
    return false;
  };

  double value = 0.0;
  bool haveValue = false;
  bool fromGramsUnit = false;

  // Scale-frame fast path: ST,GS,+     40kg
  // Use the last '+' before the last 'kg' and parse only the in-between segment.
  const int lastKgPos = normalized.lastIndexOf("kg");
  const int lastPlusPos = normalized.lastIndexOf('+');
  if (!haveValue && lastKgPos > 0 && lastPlusPos >= 0 && lastPlusPos < lastKgPos) {
    String between = normalized.substring(lastPlusPos + 1, lastKgPos);
    between.trim();
    // Keep only sign/digits/dot/spaces, then collapse spaces so strtod sees a clean number token.
    String cleaned = "";
    cleaned.reserve(between.length());
    for (int i = 0; i < between.length(); i++) {
      char c = between.charAt(i);
      if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == ' ') {
        cleaned += c;
      }
    }
    cleaned.trim();
    if (cleaned.length() > 0) {
      String compact = "";
      compact.reserve(cleaned.length());
      for (int i = 0; i < cleaned.length(); i++) {
        char c = cleaned.charAt(i);
        if (c != ' ') {
          compact += c;
        }
      }
      if (compact.length() > 0) {
        value = strtod(compact.c_str(), nullptr);
        haveValue = true;
      }
    }
  }

  for (int i = 1; i < normalized.length(); i++) {
    if (normalized.charAt(i - 1) == 'k' && normalized.charAt(i) == 'g') {
      double candidate = 0.0;
      if (extractNumberBefore(i - 1, candidate)) {
        value = candidate;
        haveValue = true;
      }
    }
  }

  if (!haveValue) {
    for (int i = 1; i < normalized.length(); i++) {
      const char c = normalized.charAt(i);
      const char prev = normalized.charAt(i - 1);
      const char next = (i + 1 < normalized.length()) ? normalized.charAt(i + 1) : '\0';
      const bool nextIsAlpha = std::isalpha(static_cast<unsigned char>(next)) != 0;
      if (c == 'g' && prev != 'k' && !nextIsAlpha) {
        if (extractNumberBefore(i, value)) {
          haveValue = true;
          fromGramsUnit = true;
          break;
        }
      }
    }
  }

  if (!haveValue) {
    haveValue = extractLastNumberToken(value);
  }

  if (!haveValue) {
    return false;
  }

  // Reject placeholders and punctuation-only "numbers" (e.g. "--" parsed as 0 by strtod).
  bool sawDigit = false;
  for (int i = 0; i < normalized.length(); i++) {
    char c = normalized.charAt(i);
    if (c >= '0' && c <= '9') {
      sawDigit = true;
      break;
    }
  }
  if (!sawDigit) {
    return false;
  }

  double kg = fromGramsUnit ? (value / 1000.0) : value;

  if (std::isnan(kg) || std::isinf(kg)) {
    return false;
  }

  char numBuf[24];
  // Keep two decimals max, then strip trailing zeros/dot to stay compact on 16x2 LCD.
  snprintf(numBuf, sizeof(numBuf), "%.2f", kg);
  String compact = String(numBuf);
  while (compact.endsWith("0")) {
    compact.remove(compact.length() - 1);
  }
  if (compact.endsWith(".")) {
    compact.remove(compact.length() - 1);
  }
  compact.trim();
  if (compact.length() == 0) {
    return false;
  }
  outDisplay = compact + " KG";
  if (outDisplay.length() > 16) {
    outDisplay = outDisplay.substring(0, 16);
  }
  return true;
}

void DisplayService::handleBridgeModeChange() {
  DisplayState state = _state;
  
  // Disconnect all bridges first
  disconnectWebSocketBridge();
  disconnectMqttBridge();
  #if FT_ENABLED(FT_BLE)
  disconnectBleBridge();
  #endif
  
  // Connect based on selected mode
  if (state.bridgeMode == "websocket") {
    connectWebSocketBridge();
  } else if (state.bridgeMode == "mqtt") {
    connectMqttBridge();
  }
  #if FT_ENABLED(FT_BLE)
  else if (state.bridgeMode == "ble") {
    connectBleBridge();
  }
  #endif

  if (state.bridgeMode == "off") {
    restoreIdleMarketingLines();
  }
}

bool DisplayService::didBridgeConnectivitySettingsChange() {
  DisplayState s = _state;
  if (!_bridgeSettingsCacheValid) {
    return true;
  }
  return s.bridgeMode != _bridgeModeCached || s.serialDeviceIP != _bridgeSerialIpCached ||
         s.serialDevicePort != _bridgeSerialPortCached || s.serialMqttTopic != _bridgeMqttTopicCached ||
         s.serialBleServiceUuid != _bridgeBleSvcCached || s.serialBleCharUuid != _bridgeBleChrCached ||
         s.serialWsPath != _bridgeSerialWsPathCached;
}

void DisplayService::cacheBridgeConnectivitySettings() {
  DisplayState s = _state;
  _bridgeModeCached = s.bridgeMode;
  _bridgeSerialIpCached = s.serialDeviceIP;
  _bridgeSerialPortCached = s.serialDevicePort;
  _bridgeMqttTopicCached = s.serialMqttTopic;
  _bridgeBleSvcCached = s.serialBleServiceUuid;
  _bridgeBleChrCached = s.serialBleCharUuid;
  _bridgeSerialWsPathCached = s.serialWsPath;
  _bridgeSettingsCacheValid = true;
}

void DisplayService::onSerialWebSocketEvent(WStype_t type, uint8_t* payload, size_t length) {
  auto appendPayload = [](String& acc, uint8_t* p, size_t len) {
    if (!p || len == 0) {
      return;
    }
    for (size_t i = 0; i < len; i++) {
      acc += static_cast<char>(p[i]);
    }
  };

  switch (type) {
    case WStype_ERROR:
      Serial.printf("[Display] WS bridge error (len=%u)\n", (unsigned)length);
      if (payload && length > 0) {
        Serial.write(payload, length);
        Serial.println();
      }
      break;
    case WStype_TEXT:
    case WStype_BIN:
      _serialWsFragmentBuf = "";
      if (payload && length > 0) {
        onSerialDataReceived(parseLastLineFromBridgePayload(payload, length), "websocket");
      }
      break;
    case WStype_FRAGMENT_TEXT_START:
    case WStype_FRAGMENT_BIN_START:
      _serialWsFragmentBuf = "";
      appendPayload(_serialWsFragmentBuf, payload, length);
      break;
    case WStype_FRAGMENT:
      appendPayload(_serialWsFragmentBuf, payload, length);
      break;
    case WStype_FRAGMENT_FIN:
      appendPayload(_serialWsFragmentBuf, payload, length);
      if (_serialWsFragmentBuf.length() > 0) {
        onSerialDataReceived(
            parseLastLineFromBridgePayload(_serialWsFragmentBuf.c_str(), _serialWsFragmentBuf.length()),
            "websocket");
      }
      _serialWsFragmentBuf = "";
      break;
    case WStype_CONNECTED:
      Serial.println("[Display] WebSocket bridge connected");
      if (!pullSerialSnapshotOnce()) {
        showBridgeConnectedPlaceholder("websocket");
      }
      break;
    case WStype_DISCONNECTED:
      Serial.println("[Display] WebSocket bridge disconnected");
      _serialWsFragmentBuf = "";
      break;
    default:
      break;
  }
}

void DisplayService::connectWebSocketBridge() {
  DisplayState state = _state;

  if (state.serialDeviceIP.isEmpty()) {
    Serial.println("[Display] Cannot connect WS bridge: no IP configured");
    return;
  }

  String wsPath = state.serialWsPath;
  wsPath.trim();
  if (wsPath.length() == 0) {
    wsPath = "/ws/serial";
  }
  if (!wsPath.startsWith("/")) {
    wsPath = "/" + wsPath;
  }

  String accessToken;
  if (fetchSerialAccessToken(state.serialDeviceIP, state.serialDevicePort, accessToken)) {
    wsPath += (wsPath.indexOf('?') >= 0) ? "&" : "?";
    wsPath += "access_token=";
    wsPath += accessToken;
    Serial.println("[Display] WS bridge auth token acquired from /rest/signIn");
  } else {
    Serial.println("[Display] WS bridge auth token unavailable; connecting without access_token");
  }

  // Avoid Sec-WebSocket-Protocol: arduino (default) — many ESPAsyncWebServer stacks reject unknown protocols.
  // Replace Origin: file:// — some servers reject that for the upgrade request.
  _wsClient->setExtraHeaders("Origin: http://weighsoft-display.local\r\n");
  _wsClient->begin(state.serialDeviceIP.c_str(), state.serialDevicePort, wsPath.c_str(), "");
  _wsClient->setReconnectInterval(5000);

  Serial.printf("[Display] Connecting WebSocket bridge to ws://%s:%u%s (no subprotocol)\n",
                state.serialDeviceIP.c_str(),
                state.serialDevicePort,
                wsPath.c_str());
}

void DisplayService::disconnectWebSocketBridge() {
  _serialWsFragmentBuf = "";
  if (_wsClient && _wsClient->isConnected()) {
    _wsClient->disconnect();
    Serial.println("[Display] WebSocket bridge disconnected");
  }
}

void DisplayService::connectMqttBridge() {
  DisplayState state = _state;
  
  if (state.serialMqttTopic.isEmpty()) {
    Serial.println("[Display] Cannot connect MQTT bridge: no topic configured");
    return;
  }
  
  if (_mqttClient->connected()) {
    _mqttClient->subscribe(state.serialMqttTopic.c_str(), 0);
    _currentMqttSub = state.serialMqttTopic;
    Serial.printf("[Display] Subscribed to MQTT topic: %s\n", state.serialMqttTopic.c_str());
    showBridgeConnectedPlaceholder("mqtt");
  } else {
    Serial.println("[Display] MQTT client not connected, will subscribe on connect");
  }
}

void DisplayService::disconnectMqttBridge() {
  if (!_currentMqttSub.isEmpty() && _mqttClient->connected()) {
    _mqttClient->unsubscribe(_currentMqttSub.c_str());
    Serial.printf("[Display] Unsubscribed from MQTT topic: %s\n", _currentMqttSub.c_str());
    _currentMqttSub = "";
  }
}

#if FT_ENABLED(FT_BLE)
DisplayService* DisplayService::_instance = nullptr;

void DisplayService::connectBleBridge() {
  DisplayState state = _state;
  
  if (state.serialBleServiceUuid.isEmpty() || state.serialBleCharUuid.isEmpty()) {
    Serial.println("[Display] Cannot connect BLE bridge: UUIDs not configured");
    return;
  }
  
  // Initialize BLE if not already done
  if (_bleClient == nullptr) {
    _bleClient = BLEDevice::createClient();
    Serial.println("[Display] BLE client created for bridge");
  }
  
  // Start scanning for Serial device
  Serial.printf("[Display] Scanning for BLE device with service UUID: %s\n", 
    state.serialBleServiceUuid.c_str());
  BLEScan* pBLEScan = BLEDevice::getScan();
  pBLEScan->setActiveScan(true);
  
  BLEScanResults foundDevices = pBLEScan->start(5, false);
  
  // Look for device advertising our service UUID
  for (int i = 0; i < foundDevices.getCount(); i++) {
    BLEAdvertisedDevice device = foundDevices.getDevice(i);
    
    if (device.haveServiceUUID() && 
        device.isAdvertisingService(BLEUUID(state.serialBleServiceUuid.c_str()))) {
      
      Serial.printf("[Display] Found Serial device: %s\n", device.getAddress().toString().c_str());
      
      // Connect to device
      if (_bleClient->connect(&device)) {
        Serial.println("[Display] BLE connected");
        
        // Get service
        BLERemoteService* pRemoteService = _bleClient->getService(state.serialBleServiceUuid.c_str());
        if (pRemoteService == nullptr) {
          Serial.println("[Display] Failed to find service");
          _bleClient->disconnect();
          return;
        }
        
        // Get characteristic
        _bleRemoteChar = pRemoteService->getCharacteristic(state.serialBleCharUuid.c_str());
        if (_bleRemoteChar == nullptr) {
          Serial.println("[Display] Failed to find characteristic");
          _bleClient->disconnect();
          return;
        }
        
        // Register for notifications
        if (_bleRemoteChar->canNotify()) {
          _bleRemoteChar->registerForNotify(bleNotifyCallback);
          Serial.println("[Display] Subscribed to BLE notifications");
          showBridgeConnectedPlaceholder("ble");
        }
        
        return;
      }
    }
  }
  
  Serial.println("[Display] Serial device not found via BLE scan");
}

void DisplayService::disconnectBleBridge() {
  if (_bleClient && _bleClient->isConnected()) {
    _bleClient->disconnect();
    Serial.println("[Display] BLE bridge disconnected");
  }
  _bleRemoteChar = nullptr;
}

void DisplayService::bleNotifyCallback(BLERemoteCharacteristic* pChar, 
                                        uint8_t* pData, size_t length, bool isNotify) {
  if (_instance) {
    _instance->onSerialDataReceived(parseLastLineFromBridgePayload(pData, length), "ble");
  }
}
#endif
