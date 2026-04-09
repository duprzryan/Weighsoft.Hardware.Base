#include <examples/display/DisplayService.h>
#include <Wire.h>
#include <cstdlib>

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
      deserializeJson(doc, payload, length);
      const char* lastLine = doc["last_line"] | "";
      onSerialDataReceived(String(lastLine), "websocket");
    } else if (type == WStype_CONNECTED) {
      Serial.println("[Display] WebSocket bridge connected");
    } else if (type == WStype_DISCONNECTED) {
      Serial.println("[Display] WebSocket bridge disconnected");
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
  addUpdateHandler([&](const String& originId) { onConfigUpdated(); }, false);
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
  
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32)
  Wire.setPins(DISPLAY_I2C_SDA, DISPLAY_I2C_SCL);
  Serial.printf("[Display] I2C SDA=GPIO%u SCL=GPIO%u\n", (unsigned)DISPLAY_I2C_SDA, (unsigned)DISPLAY_I2C_SCL);
#endif

  // Initialize LCD with current I2C address
  _lcd = new LiquidCrystal_I2C(_state.i2cAddress, 16, 2);
  _lcd->init();
  _lcd->backlight();
  
  // Display welcome message
  onConfigUpdated();

#if defined(ESP32) && (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32))
  Serial1.begin(9600, SERIAL_8N1, DISPLAY_SCALE_UART_RX, DISPLAY_SCALE_UART_TX);
  _uartRxBuffer.reserve(200);
  Serial.printf("[Display] Scale UART Serial1 @ %lu baud RX=GPIO%d TX=GPIO%d\n",
                9600UL,
                DISPLAY_SCALE_UART_RX,
                DISPLAY_SCALE_UART_TX);
#endif
}

void DisplayService::loop() {
  if (_wsClient) {
    _wsClient->loop();
  }
#if defined(ESP32) && (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32))
  pollScaleUart();
#endif
}

void DisplayService::onConfigUpdated() {
  if (_lcd == nullptr) {
    return;
  }
  
  DisplayState state = _state;
  
  // Handle I2C address change (requires reinit)
  static uint8_t lastAddress = 0x27;
  if (state.i2cAddress != lastAddress) {
    delete _lcd;
    _lcd = new LiquidCrystal_I2C(state.i2cAddress, 16, 2);
    _lcd->init();
    lastAddress = state.i2cAddress;
  }
  
  // Build combined text from whatever updated state (REST / WebSocket / MQTT / bridge).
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
  if (tryExtractWeightInKgLine(combined, kgLine)) {
    lcdRow1 = formatCentered16("Weight");
    lcdRow2 = formatCentered16(kgLine);
  } else {
    lcdRow1 = formatCentered16(state.line1);
    lcdRow2 = formatCentered16(state.line2);
  }

  _lcd->clear();
  _lcd->setCursor(0, 0);
  _lcd->print(lcdRow1);
  _lcd->setCursor(0, 1);
  _lcd->print(lcdRow2);
  
  // Control backlight
  if (state.backlight) {
    _lcd->backlight();
  } else {
    _lcd->noBacklight();
  }
  
  // Handle Serial bridge mode changes
  handleBridgeModeChange();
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

void DisplayService::onSerialDataReceived(const String& lastLine, const char* source) {
  Serial.printf("[Display] Received from %s: %s\n", source, lastLine.c_str());

  // Normalize raw serial payload into a clean 16x2 view:
  // row1: centered title, row2: centered weight in kg only.
  String weightDisplay = extractWeightInKgDisplay(lastLine);
  _state.line1 = formatCentered16("Weight");
  _state.line2 = formatCentered16(weightDisplay);
  
  // Update LCD
  if (_lcd != nullptr) {
    _lcd->clear();
    _lcd->setCursor(0, 0);
    _lcd->print(_state.line1);
    _lcd->setCursor(0, 1);
    _lcd->print(_state.line2);
  }
  
  // Broadcast state update to all channels
  update([](DisplayState& state) { return StateUpdateResult::CHANGED; }, "serial_bridge");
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

  double value = 0.0;
  bool haveValue = false;
  bool hasKgUnit = false;
  bool hasGUnit = false;

  auto parseNumberEndingAt = [&](int endInclusive) {
    int start = endInclusive;
    while (start >= 0) {
      char c = normalized.charAt(start);
      if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+') {
        start--;
      } else {
        break;
      }
    }
    start++;
    if (start <= endInclusive) {
      String token = normalized.substring(start, endInclusive + 1);
      token.trim();
      if (token.length() > 0) {
        value = strtod(token.c_str(), nullptr);
        haveValue = true;
      }
    }
  };

  int kgPos = normalized.indexOf("kg");
  if (kgPos > 0) {
    hasKgUnit = true;
    parseNumberEndingAt(kgPos - 1);
  }

  if (!haveValue) {
    for (int i = 1; i < normalized.length(); i++) {
      if (normalized.charAt(i) == 'g' && normalized.charAt(i - 1) != 'k') {
        hasGUnit = true;
        parseNumberEndingAt(i - 1);
        if (haveValue) {
          break;
        }
      }
    }
  }

  if (!haveValue) {
    String token = "";
    for (int i = 0; i < normalized.length(); i++) {
      char c = normalized.charAt(i);
      if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+') {
        token += c;
      } else if (token.length() > 0) {
        value = strtod(token.c_str(), nullptr);
        haveValue = true;
        break;
      }
    }
    if (!haveValue && token.length() > 0) {
      value = strtod(token.c_str(), nullptr);
      haveValue = true;
    }
  }

  if (!haveValue) {
    return false;
  }

  double kg = value;
  if (hasGUnit) {
    kg = value / 1000.0;
  } else if (!hasKgUnit) {
    // No explicit unit: treat large values as grams (common scale payload format).
    if (value >= 100.0) {
      kg = value / 1000.0;
    }
  }

  char buf[24];
  snprintf(buf, sizeof(buf), "%.0f kg", kg);
  outDisplay = String(buf);
  return true;
}

String DisplayService::extractWeightInKgDisplay(const String& raw) {
  String out;
  if (tryExtractWeightInKgLine(raw, out)) {
    return out;
  }
  return "-- kg";
}

void DisplayService::pollScaleUart() {
#if !defined(ESP32) || (!defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(CONFIG_IDF_TARGET_ESP32))
  return;
#else
  while (Serial1.available()) {
    int ch = Serial1.read();
    if (ch < 0) {
      break;
    }
    char c = (char)ch;
    if (c == '\r' || c == '\n') {
      _uartRxBuffer.trim();
      if (_uartRxBuffer.length() > 0) {
        onSerialDataReceived(_uartRxBuffer, "uart");
      }
      _uartRxBuffer = "";
      continue;
    }
    if (_uartRxBuffer.length() < 200) {
      _uartRxBuffer += c;
    }
  }
#endif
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
