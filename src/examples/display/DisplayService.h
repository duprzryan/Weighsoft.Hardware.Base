#ifndef DisplayService_h
#define DisplayService_h

#include <HttpEndpoint.h>
#include <FSPersistence.h>
#include <MqttPubSub.h>
#include <WebSocketTxRx.h>
#include <SettingValue.h>
#if defined(DISPLAY_LCD_PARALLEL)
#include <LiquidCrystal.h>
#else
#include <LiquidCrystal_I2C.h>
#endif
#include <WebSocketsClient.h>

#if FT_ENABLED(FT_BLE)
#include <BlePubSub.h>
#include <BLEServer.h>
#include <BLEService.h>
#include <BLECharacteristic.h>
#include <BLEDevice.h>
#include <BLEClient.h>
#endif

#define DISPLAY_ENDPOINT_PATH "/rest/display"
#define DISPLAY_SOCKET_PATH "/ws/display"

// Allow longer combined scale payloads in state; LCD still renders 16x2 after formatting.
#define DISPLAY_LINE_MAX_CHARS 48

// I2C pins for the LCD backpack. On ESP32, DisplayService::begin() runs Wire.begin(SDA,SCL) before init; the
// LiquidCrystal driver skips Wire.begin() on ESP32 so pins and 100kHz clock stay applied.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define DISPLAY_I2C_SDA 8
#define DISPLAY_I2C_SCL 9
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define DISPLAY_I2C_SDA 21
#define DISPLAY_I2C_SCL 22
#endif

// Parallel 4-bit HD44780 (no I2C backpack). Tie LCD pin 5 (R/W) to GND. Use PCB pot for V0 (contrast), not a GPIO.
#if defined(DISPLAY_LCD_PARALLEL)
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define DISPLAY_PAR_RS 10
#define DISPLAY_PAR_EN 11
#define DISPLAY_PAR_D4 12
#define DISPLAY_PAR_D5 13
#define DISPLAY_PAR_D6 14
#define DISPLAY_PAR_D7 21
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define DISPLAY_PAR_RS 13
#define DISPLAY_PAR_EN 14
#define DISPLAY_PAR_D4 27
#define DISPLAY_PAR_D5 26
#define DISPLAY_PAR_D6 25
#define DISPLAY_PAR_D7 33
#elif defined(ARDUINO_ARCH_ESP8266)
#define DISPLAY_PAR_RS 4
#define DISPLAY_PAR_EN 5
#define DISPLAY_PAR_D4 13
#define DISPLAY_PAR_D5 12
#define DISPLAY_PAR_D6 14
#define DISPLAY_PAR_D7 15
#else
#error DISPLAY_LCD_PARALLEL: add DISPLAY_PAR_* pin defines for this MCU in DisplayService.h
#endif
#endif

class DisplayState {
 public:
  String line1;
  String line2;
  uint8_t i2cAddress;
  bool pcf8574AltLayout;
  bool backlight;
  bool backlightActiveLow = false;

  // Serial bridge configuration
  String bridgeMode;
  String serialDeviceIP;
  uint16_t serialDevicePort;
  String serialMqttTopic;
  String serialBleServiceUuid;
  String serialBleCharUuid;
  /** WebSocket path on the Serial ESP (default /ws/serial). Must match Serial device WebSocketTxRx path. */
  String serialWsPath;

  static void read(DisplayState& state, JsonObject& root) {
    root["line1"] = state.line1;
    root["line2"] = state.line2;
    root["i2c_address"] = state.i2cAddress;
    root["pcf8574_alt_layout"] = state.pcf8574AltLayout;
    root["backlight"] = state.backlight;
    root["backlight_active_low"] = state.backlightActiveLow;

    // Serial bridge fields
    root["bridge_mode"] = state.bridgeMode;
    root["serial_device_ip"] = state.serialDeviceIP;
    root["serial_device_port"] = state.serialDevicePort;
    root["serial_mqtt_topic"] = state.serialMqttTopic;
    root["serial_ble_service_uuid"] = state.serialBleServiceUuid;
    root["serial_ble_char_uuid"] = state.serialBleCharUuid;
    root["serial_ws_path"] = state.serialWsPath.length() > 0 ? state.serialWsPath : String("/ws/serial");
  }

  static StateUpdateResult update(JsonObject& root, DisplayState& state) {
    bool changed = false;

    // WebSocket/REST clients often send partial JSON. Only apply keys that are present so we do not
    // wipe line1/line2 or reset bridge_mode to defaults (which cleared live weight on the LCD).
    if (root.containsKey("line1") && !root["line1"].isNull()) {
      String newLine1 = root["line1"].as<String>();
      if (newLine1.length() > DISPLAY_LINE_MAX_CHARS) {
        newLine1 = newLine1.substring(0, DISPLAY_LINE_MAX_CHARS);
      }
      if (state.line1 != newLine1) {
        state.line1 = newLine1;
        changed = true;
      }
    }

    if (root.containsKey("line2") && !root["line2"].isNull()) {
      String newLine2 = root["line2"].as<String>();
      if (newLine2.length() > DISPLAY_LINE_MAX_CHARS) {
        newLine2 = newLine2.substring(0, DISPLAY_LINE_MAX_CHARS);
      }
      if (state.line2 != newLine2) {
        state.line2 = newLine2;
        changed = true;
      }
    }

    if (root.containsKey("i2c_address") && !root["i2c_address"].isNull()) {
      uint8_t newAddress = root["i2c_address"].as<uint8_t>();
      if (state.i2cAddress != newAddress) {
        state.i2cAddress = newAddress;
        changed = true;
      }
    }

    if (root.containsKey("pcf8574_alt_layout") && !root["pcf8574_alt_layout"].isNull()) {
      bool newPcfAlt = root["pcf8574_alt_layout"].as<bool>();
      if (state.pcf8574AltLayout != newPcfAlt) {
        state.pcf8574AltLayout = newPcfAlt;
        changed = true;
      }
    }

    if (root.containsKey("backlight") && !root["backlight"].isNull()) {
      bool newBacklight = root["backlight"].as<bool>();
      if (state.backlight != newBacklight) {
        state.backlight = newBacklight;
        changed = true;
      }
    }

    if (root.containsKey("backlight_active_low") && !root["backlight_active_low"].isNull()) {
      bool newBacklightActiveLow = root["backlight_active_low"].as<bool>();
      if (state.backlightActiveLow != newBacklightActiveLow) {
        state.backlightActiveLow = newBacklightActiveLow;
        changed = true;
      }
    }

    if (root.containsKey("bridge_mode") && !root["bridge_mode"].isNull()) {
      String newMode = root["bridge_mode"].as<String>();
      if (state.bridgeMode != newMode) {
        state.bridgeMode = newMode;
        changed = true;
      }
    }

    if (root.containsKey("serial_device_ip") && !root["serial_device_ip"].isNull()) {
      String newIP = root["serial_device_ip"].as<String>();
      if (state.serialDeviceIP != newIP) {
        state.serialDeviceIP = newIP;
        changed = true;
      }
    }

    if (root.containsKey("serial_device_port") && !root["serial_device_port"].isNull()) {
      uint16_t newPort = root["serial_device_port"].as<uint16_t>();
      if (state.serialDevicePort != newPort) {
        state.serialDevicePort = newPort;
        changed = true;
      }
    }

    if (root.containsKey("serial_mqtt_topic") && !root["serial_mqtt_topic"].isNull()) {
      String newTopic = root["serial_mqtt_topic"].as<String>();
      if (state.serialMqttTopic != newTopic) {
        state.serialMqttTopic = newTopic;
        changed = true;
      }
    }

    if (root.containsKey("serial_ble_service_uuid") && !root["serial_ble_service_uuid"].isNull()) {
      String newBleService = root["serial_ble_service_uuid"].as<String>();
      if (state.serialBleServiceUuid != newBleService) {
        state.serialBleServiceUuid = newBleService;
        changed = true;
      }
    }

    if (root.containsKey("serial_ble_char_uuid") && !root["serial_ble_char_uuid"].isNull()) {
      String newBleChar = root["serial_ble_char_uuid"].as<String>();
      if (state.serialBleCharUuid != newBleChar) {
        state.serialBleCharUuid = newBleChar;
        changed = true;
      }
    }

    if (root.containsKey("serial_ws_path") && !root["serial_ws_path"].isNull()) {
      String newWsPath = root["serial_ws_path"].as<String>();
      newWsPath.trim();
      if (newWsPath.length() == 0) {
        newWsPath = "/ws/serial";
      }
      if (!newWsPath.startsWith("/")) {
        newWsPath = "/" + newWsPath;
      }
      if (state.serialWsPath != newWsPath) {
        state.serialWsPath = newWsPath;
        changed = true;
      }
    }

    return changed ? StateUpdateResult::CHANGED : StateUpdateResult::UNCHANGED;
  }
};

class DisplayService : public StatefulService<DisplayState> {
 public:
  DisplayService(AsyncWebServer* server,
                 SecurityManager* securityManager,
                 AsyncMqttClient* mqttClient
#if FT_ENABLED(FT_BLE)
                 ,
                 BLEServer* bleServer
#endif
                 );
  void begin();
  void loop();

  /**
   * True when Serial Bridge mode is WebSocket and the outbound client is not connected
   * (including missing IP). Used by main for status LED (fast blink while WiFi is up).
   */
  bool isSerialWebSocketDisconnected();

#if FT_ENABLED(FT_BLE)
  void setBleServer(BLEServer* bleServer) { _bleServer = bleServer; }
  void configureBle();
#endif

 private:
  HttpEndpoint<DisplayState> _httpEndpoint;
  FSPersistence<DisplayState> _fsPersistence;
  MqttPubSub<DisplayState> _mqttPubSub;
  WebSocketTxRx<DisplayState> _webSocket;
  AsyncMqttClient* _mqttClient;

  // Hardware
#if defined(DISPLAY_LCD_PARALLEL)
  LiquidCrystal* _lcd;
#else
  LiquidCrystal_I2C* _lcd;
#endif
  volatile bool _lcdRenderPending = false;
#if !defined(DISPLAY_LCD_PARALLEL)
  uint8_t _lastLcdI2cAddress = 0xFF;
  bool _lastLcdPcfAltLayout = false;
  bool _lastLcdBacklightActiveLow = false;
#endif

  // Serial bridge - WebSocket client
  WebSocketsClient* _wsClient;
  String _serialWsFragmentBuf;
  String _currentMqttSub;

  // Inline MQTT configuration - single-layer pattern
  String _mqttBasePath;

  // Last-applied serial-bridge settings (avoid reconnecting on every line1/line2 WS update).
  String _bridgeModeCached;
  String _bridgeSerialIpCached;
  uint16_t _bridgeSerialPortCached = 80;
  String _bridgeMqttTopicCached;
  String _bridgeBleSvcCached;
  String _bridgeBleChrCached;
  String _bridgeSerialWsPathCached;
  bool _bridgeSettingsCacheValid = false;

#if FT_ENABLED(FT_BLE)
  BlePubSub<DisplayState> _blePubSub;
  BLEServer* _bleServer;
  BLEService* _bleService;
  BLECharacteristic* _bleCharacteristic;
  
  // Serial bridge - BLE client
  BLEClient* _bleClient;
  BLERemoteCharacteristic* _bleRemoteChar;
  static DisplayService* _instance;
  
  // Inline BLE configuration - single-layer pattern
  static constexpr const char* BLE_SERVICE_UUID = "a8f3d5e0-8b2c-4f1a-9d6e-3c7b4a5f1e8d";
  static constexpr const char* BLE_CHAR_UUID = "a8f3d5e1-8b2c-4f1a-9d6e-3c7b4a5f1e8d";
#endif

  void configureMqtt();
  void onConfigUpdated(const String& originId);
  void restoreIdleMarketingLines();
  void renderLcdFromState();
  String formatCentered16(const String& value);
  bool tryExtractWeightInKgLine(const String& raw, String& outDisplay);
  
  // Serial bridge handlers
  void onSerialDataReceived(const String& lastLine, const char* source);
  /** Weight-style placeholder until first serial line; clears marketing idle. */
  void showBridgeConnectedPlaceholder(const char* source);
  /** Apply one serial/bridge line: parsed kg (large) or raw text on two rows. */
  void applyBridgeLineToState(const String& trimmedLine, const String& originId);
  bool pullSerialSnapshotOnce();
  void onSerialWebSocketEvent(WStype_t type, uint8_t* payload, size_t length);
  void connectWebSocketBridge();
  void disconnectWebSocketBridge();
  void connectMqttBridge();
  void disconnectMqttBridge();
  void handleBridgeModeChange();
  bool didBridgeConnectivitySettingsChange();
  void cacheBridgeConnectivitySettings();
  
#if FT_ENABLED(FT_BLE)
  void connectBleBridge();
  void disconnectBleBridge();
  static void bleNotifyCallback(BLERemoteCharacteristic* pChar, uint8_t* pData, size_t length, bool isNotify);
#endif

  // Skip redundant HD44780 writes when the physical frame is unchanged (reduces I2C flicker).
  String _lastPhysicalRow1;
  String _lastPhysicalRow2;
  bool _lastPhysicalBacklight = true;
#if !defined(DISPLAY_LCD_PARALLEL)
  uint8_t _lastPhysicalI2cAddress = 0xFF;
  bool _lastPhysicalPcfAlt = false;
  bool _lastPhysicalBacklightActiveLow = false;
#endif
};

#endif
