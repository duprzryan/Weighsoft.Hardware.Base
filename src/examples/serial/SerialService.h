#ifndef SerialService_h
#define SerialService_h

#include <FS.h>
#include <FSPersistence.h>
#include <HttpEndpoint.h>
#include <MqttPubSub.h>
#include <WebSocketTxRx.h>
#if FT_ENABLED(FT_BLE)
#include <BlePubSub.h>
#include <BLEServer.h>
#include <BLEService.h>
#include <BLECharacteristic.h>
#endif

#define SERIAL_LINE_MAX_CHARS 256
#define SERIAL_DEFAULT_BAUD 9600

#define SERIAL_ENDPOINT_PATH "/rest/serial"
#define SERIAL_SOCKET_PATH "/ws/serial"

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define SERIAL_HAS_HARDWARE_BRIDGE 1
#define SERIAL_HW_PORT Serial1
#define SERIAL_RX_PIN 18
#define SERIAL_TX_PIN 17
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define SERIAL_HAS_HARDWARE_BRIDGE 1
#define SERIAL_HW_PORT Serial2
#define SERIAL_RX_PIN 16
#define SERIAL_TX_PIN 17
#else
#define SERIAL_HAS_HARDWARE_BRIDGE 0
#endif

class SerialState {
 public:
  String lastLine;
  uint32_t baudRate;

  static void read(SerialState& state, JsonObject& root) {
    root["last_line"] = state.lastLine;
    root["baud_rate"] = state.baudRate;
#if SERIAL_HAS_HARDWARE_BRIDGE
    root["uart_rx_pin"] = SERIAL_RX_PIN;
    root["uart_tx_pin"] = SERIAL_TX_PIN;
#endif
  }

  static StateUpdateResult update(JsonObject& root, SerialState& state) {
    bool changed = false;

    if (!root["baud_rate"].isNull()) {
      uint32_t newBaud = root["baud_rate"].as<uint32_t>();
      if (newBaud >= 300 && newBaud <= 921600 && state.baudRate != newBaud) {
        state.baudRate = newBaud;
        changed = true;
      }
    }

    if (!root["last_line"].isNull()) {
      String newLine = root["last_line"].as<String>();
      if (newLine.length() > SERIAL_LINE_MAX_CHARS) {
        newLine = newLine.substring(0, SERIAL_LINE_MAX_CHARS);
      }
      if (state.lastLine != newLine) {
        state.lastLine = newLine;
        changed = true;
      }
    }

    return changed ? StateUpdateResult::CHANGED : StateUpdateResult::UNCHANGED;
  }
};

class SerialService : public StatefulService<SerialState> {
 public:
  SerialService(AsyncWebServer* server,
                SecurityManager* securityManager,
                AsyncMqttClient* mqttClient,
                FS* fs
#if FT_ENABLED(FT_BLE)
                ,
                BLEServer* bleServer
#endif
                );
  void begin();
  void loop();

#if FT_ENABLED(FT_BLE)
  void setBleServer(BLEServer* bleServer) {
    _bleServer = bleServer;
  }
  void configureBle();
#endif

 private:
  HttpEndpoint<SerialState> _httpEndpoint;
  MqttPubSub<SerialState> _mqttPubSub;
  WebSocketTxRx<SerialState> _webSocket;
  FSPersistence<SerialState> _fsPersistence;
  AsyncMqttClient* _mqttClient;

  String _rxAssembler;
  uint32_t _lastConfiguredBaud = 0;

  String _mqttBasePath;

#if FT_ENABLED(FT_BLE)
  BlePubSub<SerialState> _blePubSub;
  BLEServer* _bleServer;
  BLEService* _bleService;
  BLECharacteristic* _bleCharacteristic;

  static constexpr const char* BLE_SERVICE_UUID = "a1b2c3d4-e5f6-47a8-b9c0-d1e2f3a4b5c6";
  static constexpr const char* BLE_CHAR_UUID = "a1b2c3d4-e5f6-47a8-b9c0-d1e2f3a4b5c7";
#endif

  void configureMqtt();
  void applyUartPins();
  void pushLineFromUart(const String& line);
};

#endif
