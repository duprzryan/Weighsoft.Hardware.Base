#include <examples/display/DisplayService.h>

namespace {

bool i2cProbeAddress(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

uint8_t discoverHd44780Backpack() {
  static const uint8_t kCandidates[] = {0x27, 0x3F, 0x38, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26};
  for (size_t i = 0; i < sizeof(kCandidates); i++) {
    uint8_t a = kCandidates[i];
    if (i2cProbeAddress(a)) {
      return a;
    }
  }
  return 0;
}

void logI2cBusScan() {
  Serial.print(F("[Display] I2C scan: "));
  int found = 0;
  for (uint8_t a = 8; a < 120; a++) {
    if (i2cProbeAddress(a)) {
      Serial.printf("0x%02X ", (unsigned)a);
      found++;
    }
  }
  if (found == 0) {
    Serial.print(F("(none)"));
  }
  Serial.println();
}

}  // namespace

void DisplayService::recreateLcd(uint8_t i2cAddr) {
  delete _lcd;
  _lcd = nullptr;

  int st = -1;
  const char* profile = nullptr;

  _lcd = new hd44780_I2Cexp(i2cAddr);
  st = _lcd->begin(16, 2);
  if (st == 0) {
    profile = "I2C autoconfig";
  }

  if (st != 0) {
    Serial.printf("[Display] LCD autoconfig begin status=%d, trying LCM1602…\n", st);
    delete _lcd;
    _lcd = new hd44780_I2Cexp(i2cAddr, I2Cexp_BOARD_LCM1602);
    st = _lcd->begin(16, 2);
    if (st == 0) {
      profile = "LCM1602";
    }
  }

  if (st != 0) {
    Serial.printf("[Display] LCM1602 begin status=%d, trying YWROBOT…\n", st);
    delete _lcd;
    _lcd = new hd44780_I2Cexp(i2cAddr, I2Cexp_BOARD_YWROBOT);
    st = _lcd->begin(16, 2);
    if (st == 0) {
      profile = "YWROBOT";
    }
  }

  if (st != 0) {
    Serial.printf("[Display] YWROBOT begin status=%d, trying GYI2CLCD…\n", st);
    delete _lcd;
    _lcd = new hd44780_I2Cexp(i2cAddr, I2Cexp_BOARD_GYI2CLCD);
    st = _lcd->begin(16, 2);
    if (st == 0) {
      profile = "GY-I2CLCD";
    }
  }

  if (st != 0) {
    Serial.printf("[Display] GYI2CLCD begin status=%d, trying MJKDZ…\n", st);
    delete _lcd;
    _lcd = new hd44780_I2Cexp(i2cAddr, I2Cexp_BOARD_MJKDZ);
    st = _lcd->begin(16, 2);
    if (st == 0) {
      profile = "MJKDZ";
    }
  }

  if (st != 0) {
    Serial.printf("[Display] All hd44780 backpack profiles failed (last status=%d)\n", st);
    delete _lcd;
    _lcd = nullptr;
    return;
  }

  Serial.printf("[Display] LCD OK (%s)\n", profile);
  _lcd->backlight();
}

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
                  AuthenticationPredicates::IS_AUTHENTICATED),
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
    _bleRemoteChar(nullptr),
    _bleScanning(false)
#endif
{
  #if FT_ENABLED(FT_BLE)
  _instance = this;
  #endif
  
  // Inline MQTT configuration using SettingValue placeholders
  // Single-layer pattern - no separate settings service needed
  _mqttBasePath = SettingValue::format("weighsoft/display/#{unique_id}");
  _mqttName = SettingValue::format("display-#{unique_id}");
  _mqttUniqueId = SettingValue::format("display-#{unique_id}");
  
  // configure MQTT callback
  _mqttClient->onConnect(std::bind(&DisplayService::configureMqtt, this));
  
  // Initialize WebSocket client for Serial bridge
  _wsClient = new WebSocketsClient();
  _wsClient->onEvent([this](WStype_t type, uint8_t* payload, size_t length) {
    if (type == WStype_TEXT) {
      DynamicJsonDocument doc(256);
      DeserializationError err = deserializeJson(doc, payload, length);
      String lineText;
      if (!err) {
        if (doc.containsKey("last_line") && !doc["last_line"].isNull()) {
          lineText = doc["last_line"].as<String>();
        } else if (doc.containsKey("line") && !doc["line"].isNull()) {
          lineText = doc["line"].as<String>();
        }
      }
      if (lineText.isEmpty() && length > 0) {
        lineText = String(reinterpret_cast<const char*>(payload), length);
        lineText.trim();
      }
      if (lineText.length() > 0) {
        onSerialDataReceived(lineText, "websocket");
      }
    } else if (type == WStype_CONNECTED) {
      Serial.println("[Display] WebSocket bridge connected");
    } else if (type == WStype_DISCONNECTED) {
      Serial.println("[Display] WebSocket bridge disconnected");
      _lastWsReconnectAttemptMs = millis();
    }
  });
  
  // Set up MQTT subscription callback for Serial bridge
  _mqttClient->onMessage([this](char* topic, char* payload,
      AsyncMqttClientMessageProperties properties, size_t len, size_t index, size_t total) {
    DisplayState state = _state;
    if (state.bridgeMode == "mqtt" && String(topic) == state.serialMqttTopic) {
      DynamicJsonDocument doc(256);
      deserializeJson(doc, payload, len);
      const char* lastLine = doc["last_line"] | "";
      onSerialDataReceived(String(lastLine), "mqtt");
    }
  });

  // Note: BLE will be configured via callback when BLE server is ready
  // This prevents initialization order issues

  // configure update handler to update LCD state for ALL channels
  // Origin tracking prevents feedback loops automatically
  addUpdateHandler([&](const String& originId) { onConfigUpdated(originId); }, false);
}

void DisplayService::begin() {
  // Initialize state with defaults
  _state.line1 = "Weighsoft";
  _state.line2 = "Display Ready";
  _state.i2cAddress = 0x27;
  _state.backlight = true;
  
  // Initialize Serial bridge defaults
  _state.bridgeMode = "off";
  _state.serialDeviceIP = "";
  _state.serialDevicePort = 80;
  _state.serialMqttTopic = "";
  _state.serialBleServiceUuid = "";
  _state.serialBleCharUuid = "";

#if defined(DISPLAY_I2C_SDA) && defined(DISPLAY_I2C_SCL)
  Wire.begin(DISPLAY_I2C_SDA, DISPLAY_I2C_SCL);
#else
  Wire.begin();
#endif
  Wire.setClock(80000);
  logI2cBusScan();

  uint8_t lcdAddr = discoverHd44780Backpack();
#if defined(DISPLAY_I2C_SDA) && defined(DISPLAY_I2C_SCL)
  if (lcdAddr == 0) {
    Serial.println(
        F("[Display] No LCD backpack on configured SDA/SCL — retrying GPIO21 (SDA) / GPIO22 (SCL)"));
    Wire.begin(21, 22);
    Wire.setClock(80000);
    logI2cBusScan();
    lcdAddr = discoverHd44780Backpack();
  }
#endif
  if (lcdAddr != 0) {
    _state.i2cAddress = lcdAddr;
    Serial.printf("[Display] Using LCD at I2C 0x%02X\n", (unsigned)lcdAddr);
  } else {
    Serial.println(F("[Display] WARN: no I2C ACK from known LCD addresses; trying default 0x27"));
  }

  delay(200);

  recreateLcd(_state.i2cAddress);

  Serial.println(
      F("[Display] If text is still wrong, turn the blue contrast pot; add 4.7k pull-ups on SDA/SCL if needed."));

  // Display welcome message and apply bridge mode from stored state (if any)
  onConfigUpdated("");
}

void DisplayService::loop() {
  if (_wsClient) {
    _wsClient->loop();
  }

  DisplayState bridgeState = _state;
  if (bridgeState.bridgeMode == "websocket" && _wsClient && !bridgeState.serialDeviceIP.isEmpty() &&
      !_wsClient->isConnected() && (millis() - _lastWsReconnectAttemptMs >= 5000UL)) {
    Serial.println(F("[Display] WebSocket bridge reconnecting..."));
    connectWebSocketBridge();
  }
}

void DisplayService::onConfigUpdated(const String& originId) {
  if (_lcd == nullptr) {
    return;
  }
  
  DisplayState state = _state;
  
  // Handle I2C address change (requires reinit); skip first pass (LCD just created in begin()).
  static uint8_t lastAddress = 0;
  static bool addressSeeded = false;
  if (!addressSeeded) {
    lastAddress = state.i2cAddress;
    addressSeeded = true;
  } else if (state.i2cAddress != lastAddress) {
    recreateLcd(state.i2cAddress);
    lastAddress = state.i2cAddress;
    if (_lcd == nullptr) {
      return;
    }
  }

  // Update display content
  _lcd->clear();
  _lcd->setCursor(0, 0);
  _lcd->print(state.line1);
  _lcd->setCursor(0, 1);
  _lcd->print(state.line2);
  
  // Control backlight
  if (state.backlight) {
    _lcd->backlight();
  } else {
    _lcd->noBacklight();
  }
  
  // Live serial/scale lines must not re-run bridge setup (would drop the WebSocket every packet).
  if (originId != "serial_bridge") {
    handleBridgeModeChange();
  }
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

void DisplayService::normalizeSerialPayload(const String& raw, String& line1, String& line2) {
  String cleaned = raw;
  cleaned.trim();
  cleaned.replace("\r", " ");
  cleaned.replace("\n", " ");
  while (cleaned.indexOf("  ") >= 0) {
    cleaned.replace("  ", " ");
  }
  cleaned.trim();

  line1 = cleaned.substring(0, 16);
  line2 = cleaned.length() > 16 ? cleaned.substring(16, 32) : "";
  while (line1.length() < 16) {
    line1 += ' ';
  }
  while (line2.length() < 16) {
    line2 += ' ';
  }
}

void DisplayService::onSerialDataReceived(const String& lastLine, const char* source) {
  Serial.printf("[Display] Received from %s: %s\n", source, lastLine.c_str());

  String l1;
  String l2;
  normalizeSerialPayload(lastLine, l1, l2);

  update(
      [&](DisplayState& state) {
        if (state.line1 == l1 && state.line2 == l2) {
          return StateUpdateResult::UNCHANGED;
        }
        state.line1 = l1;
        state.line2 = l2;
        return StateUpdateResult::CHANGED;
      },
      "serial_bridge");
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
}

void DisplayService::connectWebSocketBridge() {
  DisplayState state = _state;
  
  if (state.serialDeviceIP.isEmpty()) {
    Serial.println("[Display] Cannot connect WS bridge: no IP configured");
    return;
  }

  _lastWsReconnectAttemptMs = millis();

  String wsPath = "/ws/serial";
  _wsClient->begin(
    state.serialDeviceIP.c_str(),
    state.serialDevicePort,
    wsPath.c_str()
  );
  
  Serial.printf("[Display] Connecting WebSocket bridge to %s:%d%s\n",
    state.serialDeviceIP.c_str(), state.serialDevicePort, wsPath.c_str());
}

void DisplayService::disconnectWebSocketBridge() {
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
  _bleScanning = true;
  
  BLEScan* pBLEScan = BLEDevice::getScan();
  pBLEScan->setActiveScan(true);
  
  BLEScanResults foundDevices = pBLEScan->start(5, false);
  _bleScanning = false;
  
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
  DynamicJsonDocument doc(256);
  deserializeJson(doc, pData, length);
  const char* lastLine = doc["last_line"] | "";
  
  if (_instance) {
    _instance->onSerialDataReceived(String(lastLine), "ble");
  }
}
#endif
