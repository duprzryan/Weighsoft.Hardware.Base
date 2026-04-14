/**
 * One of WEIGHSOFT_FIRMWARE_DISPLAY or WEIGHSOFT_FIRMWARE_SERIAL must be set per environment
 * (see platformio.ini: node32s vs node32s_serial).
 */
#if defined(WEIGHSOFT_FIRMWARE_SERIAL) && defined(WEIGHSOFT_FIRMWARE_DISPLAY)
#error "Define only one of WEIGHSOFT_FIRMWARE_SERIAL or WEIGHSOFT_FIRMWARE_DISPLAY"
#endif
#if !defined(WEIGHSOFT_FIRMWARE_SERIAL) && !defined(WEIGHSOFT_FIRMWARE_DISPLAY)
#error "Define WEIGHSOFT_FIRMWARE_SERIAL (serial bridge) or WEIGHSOFT_FIRMWARE_DISPLAY (LCD node)"
#endif

#if defined(WEIGHSOFT_FIRMWARE_SERIAL)

#include <ESP8266React.h>
#include <examples/led/LedExampleService.h>
#include <examples/serial/SerialService.h>
#include <examples/serial/WeightForwarderService.h>

#define SERIAL_BAUD_RATE 115200

AsyncWebServer* server;
ESP8266React* esp8266React;
LedExampleService* ledExampleService;
SerialService* serialService;
WeightForwarderService* weightForwarderService;

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  delay(500);

  Serial.println(F("\n\n=== Weighsoft Serial Bridge Starting ==="));
#ifdef ESP32
  Serial.print(F("ESP-IDF version: "));
  Serial.println(esp_get_idf_version());
#endif
  Serial.print(F("Free heap: "));
  Serial.println(ESP.getFreeHeap());

  Serial.println(F("[1/6] Creating web server..."));
  server = new AsyncWebServer(80);
  Serial.println(F("[1/6] Web server created OK"));

  Serial.println(F("[2/6] Initializing framework..."));
  esp8266React = new ESP8266React(server);
  Serial.println(F("[2/6] Framework created OK"));

  Serial.println(F("[3/6] Starting framework services..."));
  esp8266React->begin();
  Serial.println(F("[3/6] Framework initialized OK"));

  Serial.println(F("[4/6] Initializing LED example service..."));
  ledExampleService = new LedExampleService(server,
                                              esp8266React->getSecurityManager(),
                                              esp8266React->getMqttClient()
#if FT_ENABLED(FT_BLE)
                                                  ,
                                              nullptr
#endif
  );
  Serial.println(F("[4/6] LED example service created OK"));

  Serial.println(F("[4/6] Initializing Serial bridge service..."));
  serialService = new SerialService(server,
                                    esp8266React->getSecurityManager(),
                                    esp8266React->getMqttClient(),
                                    esp8266React->getFS()
#if FT_ENABLED(FT_BLE)
                                        ,
                                    nullptr
#endif
  );
  Serial.println(F("[4/6] Serial service created OK"));

  Serial.println(F("[4/6] Initializing weight forwarder..."));
  weightForwarderService = new WeightForwarderService(serialService,
                                                      server,
                                                      esp8266React->getSecurityManager(),
                                                      esp8266React->getMqttClient(),
                                                      esp8266React->getFS());
  Serial.println(F("[4/6] Weight forwarder created OK"));

#if FT_ENABLED(FT_BLE)
  esp8266React->getBleSettingsService()->onBleServerStarted([](BLEServer* bleServer) {
    Serial.println(F("[BLE] Server ready"));
    if (ledExampleService) {
      ledExampleService->setBleServer(bleServer);
      ledExampleService->configureBle();
    }
    if (serialService) {
      serialService->setBleServer(bleServer);
      serialService->configureBle();
    }
  });
  Serial.println(F("[4/6] BLE callback registered OK"));
#endif

  ledExampleService->begin();
  Serial.println(F("[4/6] LED example loaded OK"));

  serialService->begin();
  Serial.println(F("[4/6] Serial service loaded OK"));

  weightForwarderService->begin();
  Serial.println(F("[4/6] Weight forwarder loaded OK"));
#if defined(ESP32)
  yield();
#endif

  Serial.println(F("[5/6] Starting web server..."));
  server->begin();
  Serial.println(F("[5/6] Web server started OK"));

  Serial.println(F("=== System Ready! ==="));
  Serial.print(F("Free heap after init: "));
  Serial.println(ESP.getFreeHeap());
}

void loop() {
  esp8266React->loop();
  if (serialService) {
    serialService->loop();
  }
  if (weightForwarderService) {
    weightForwarderService->loop();
  }
}

#elif defined(WEIGHSOFT_FIRMWARE_DISPLAY)

#include <ESP8266React.h>
#include <WiFi.h>
#include <examples/display/DisplayService.h>

#define SERIAL_BAUD_RATE 115200

#ifndef DISPLAY_STATUS_LED_PIN
#define DISPLAY_STATUS_LED_PIN 2
#endif
#ifndef DISPLAY_STATUS_LED_ACTIVE_LOW
#define DISPLAY_STATUS_LED_ACTIVE_LOW 1
#endif

namespace {

constexpr unsigned long kLedSlowBlinkMs = 500;
constexpr unsigned long kLedFastBlinkMs = 125;

void statusLedSetLit(bool lit) {
#if DISPLAY_STATUS_LED_ACTIVE_LOW
  digitalWrite(DISPLAY_STATUS_LED_PIN, lit ? LOW : HIGH);
#else
  digitalWrite(DISPLAY_STATUS_LED_PIN, lit ? HIGH : LOW);
#endif
}

enum class StatusLedMode { SlowBlink, SolidOn, FastBlink };

void statusLedLoop(StatusLedMode mode) {
  static unsigned long s_lastToggle = 0;
  static bool s_phase = false;

  if (mode == StatusLedMode::SolidOn) {
    statusLedSetLit(true);
    s_phase = true;
    s_lastToggle = millis();
    return;
  }

  const unsigned long interval = (mode == StatusLedMode::FastBlink) ? kLedFastBlinkMs : kLedSlowBlinkMs;
  const unsigned long now = millis();
  if (now - s_lastToggle >= interval) {
    s_lastToggle = now;
    s_phase = !s_phase;
    statusLedSetLit(s_phase);
  }
}

}  // namespace

AsyncWebServer* server;
ESP8266React* esp8266React;
DisplayService* displayService;

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  delay(200);

  pinMode(DISPLAY_STATUS_LED_PIN, OUTPUT);
  statusLedSetLit(false);

  Serial.println(F("\n\n=== Weighsoft Display Starting ==="));
#ifdef ESP32
  Serial.print(F("ESP-IDF version: "));
  Serial.println(esp_get_idf_version());
#endif
  Serial.print(F("Free heap: "));
  Serial.println(ESP.getFreeHeap());

  Serial.println(F("[1/5] Creating web server..."));
  server = new AsyncWebServer(80);

  Serial.println(F("[2/5] Initializing framework..."));
  esp8266React = new ESP8266React(server);

  Serial.println(F("[3/5] Starting framework services..."));
  esp8266React->begin();

  Serial.println(F("[4/5] Initializing display service..."));
  displayService = new DisplayService(server,
                                       esp8266React->getSecurityManager(),
                                       esp8266React->getMqttClient()
#if FT_ENABLED(FT_BLE)
                                           ,
                                       nullptr
#endif
  );

#if FT_ENABLED(FT_BLE)
  esp8266React->getBleSettingsService()->onBleServerStarted([](BLEServer* bleServer) {
    Serial.println(F("[BLE] Server ready"));
    if (displayService) {
      displayService->setBleServer(bleServer);
      displayService->configureBle();
    }
  });
#endif

  displayService->begin();

  Serial.println(F("[5/5] Starting web server..."));
  server->begin();

  Serial.println(F("=== Display Ready ==="));
  Serial.print(F("Free heap after init: "));
  Serial.println(ESP.getFreeHeap());
}

void loop() {
  esp8266React->loop();

  StatusLedMode ledMode = StatusLedMode::SlowBlink;
  if (WiFi.isConnected()) {
    if (displayService && displayService->isSerialWebSocketDisconnected()) {
      ledMode = StatusLedMode::FastBlink;
    } else {
      ledMode = StatusLedMode::SolidOn;
    }
  }
  statusLedLoop(ledMode);

  if (displayService) {
    displayService->loop();
  }
}

#endif
