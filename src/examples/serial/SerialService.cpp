#include <examples/serial/SerialService.h>
#include <SettingValue.h>

SerialService::SerialService(AsyncWebServer* server,
                             SecurityManager* securityManager,
                             AsyncMqttClient* mqttClient,
                             FS* fs
#if FT_ENABLED(FT_BLE)
                             ,
                             BLEServer* bleServer
#endif
                             ) :
    _httpEndpoint(SerialState::read,
                  SerialState::update,
                  this,
                  server,
                  SERIAL_ENDPOINT_PATH,
                  securityManager,
                  AuthenticationPredicates::IS_AUTHENTICATED),
    _mqttPubSub(SerialState::read, SerialState::update, this, mqttClient),
    // Public WebSocket so the Display ESP (WebSocketsClient, no JWT) can subscribe to live last_line.
    // REST remains authenticated for configuration.
    _webSocket(SerialState::read,
               SerialState::update,
               this,
               server,
               SERIAL_SOCKET_PATH,
               securityManager,
               AuthenticationPredicates::NONE_REQUIRED),
    _fsPersistence(SerialState::read, SerialState::update, this, fs, "/config/serial.json"),
    _mqttClient(mqttClient)
#if FT_ENABLED(FT_BLE)
    ,
    _blePubSub(SerialState::read, SerialState::update, this, bleServer),
    _bleServer(bleServer),
    _bleService(nullptr),
    _bleCharacteristic(nullptr)
#endif
{
  _mqttBasePath = SettingValue::format("weighsoft/serial/#{unique_id}");

  _mqttClient->onConnect(std::bind(&SerialService::configureMqtt, this));

  addUpdateHandler(
      [this](const String& /*originId*/) {
        if (_state.baudRate != _lastConfiguredBaud) {
          applyUartPins();
          _lastConfiguredBaud = _state.baudRate;
        }
      },
      false);
}

void SerialService::begin() {
  _fsPersistence.readFromFS();

  if (_state.baudRate < 300 || _state.baudRate > 921600) {
    updateWithoutPropagation([&](SerialState& s) {
      s.baudRate = SERIAL_DEFAULT_BAUD;
      return StateUpdateResult::CHANGED;
    });
  }

  applyUartPins();
  _lastConfiguredBaud = _state.baudRate;

#if SERIAL_HAS_HARDWARE_BRIDGE
  Serial.printf("[Serial] Scale UART RX=GPIO%u TX=GPIO%u baud=%lu WS=%s\n",
                static_cast<unsigned>(SERIAL_RX_PIN),
                static_cast<unsigned>(SERIAL_TX_PIN),
                static_cast<unsigned long>(_state.baudRate),
                SERIAL_SOCKET_PATH);
#else
  Serial.println(F("[Serial] UART bridge not available on this MCU build; REST/WebSocket state only."));
#endif
}

void SerialService::applyUartPins() {
#if SERIAL_HAS_HARDWARE_BRIDGE
  uint32_t baud = _state.baudRate;
  if (baud < 300 || baud > 921600) {
    baud = SERIAL_DEFAULT_BAUD;
  }
  SERIAL_HW_PORT.end();
  delay(20);
  SERIAL_HW_PORT.begin(baud, SERIAL_8N1, SERIAL_RX_PIN, SERIAL_TX_PIN);
#endif
}

void SerialService::pushLineFromUart(const String& line) {
  update(
      [&](SerialState& s) {
        s.lastLine = line;
        if (s.lastLine.length() > SERIAL_LINE_MAX_CHARS) {
          s.lastLine = s.lastLine.substring(0, SERIAL_LINE_MAX_CHARS);
        }
        return StateUpdateResult::CHANGED;
      },
      "uart");
}

void SerialService::loop() {
#if SERIAL_HAS_HARDWARE_BRIDGE
  while (SERIAL_HW_PORT.available()) {
    int c = SERIAL_HW_PORT.read();
    if (c < 0) {
      break;
    }
    const char ch = static_cast<char>(c);
    if (ch == '\r') {
      continue;
    }
    if (ch == '\n') {
      String line = _rxAssembler;
      _rxAssembler = "";
      line.trim();
      if (line.length() > 0) {
        pushLineFromUart(line);
      }
    } else {
      if (_rxAssembler.length() < SERIAL_LINE_MAX_CHARS) {
        _rxAssembler += ch;
      }
    }
  }
#endif
}

void SerialService::configureMqtt() {
  if (!_mqttClient->connected()) {
    return;
  }

  const String pubTopic = _mqttBasePath + "/state";
  const String subTopic = _mqttBasePath + "/set";
  _mqttPubSub.configureTopics(pubTopic, subTopic);
}

#if FT_ENABLED(FT_BLE)
void SerialService::configureBle() {
  if (_bleServer == nullptr) {
    Serial.println(F("[Serial] BLE server not available, skipping BLE configuration"));
    return;
  }

  Serial.println(F("[Serial] Configuring BLE service..."));

  _bleService = _bleServer->createService(BLE_SERVICE_UUID);
  _bleCharacteristic = _bleService->createCharacteristic(BLE_CHAR_UUID,
                                                           BLECharacteristic::PROPERTY_READ |
                                                               BLECharacteristic::PROPERTY_WRITE |
                                                               BLECharacteristic::PROPERTY_NOTIFY);
  _blePubSub.configureCharacteristic(_bleCharacteristic);
  _bleService->start();

  Serial.printf("[Serial] BLE service configured - Service UUID: %s, Char UUID: %s\n",
                BLE_SERVICE_UUID,
                BLE_CHAR_UUID);
}
#endif
