#ifndef WeightForwarderService_h
#define WeightForwarderService_h

#include <FS.h>
#include <FSPersistence.h>
#include <HttpEndpoint.h>
#include <StatefulService.h>

#include <examples/serial/SerialService.h>

#include <WebSocketsClient.h>

class AsyncMqttClient;

#define WEIGHT_FORWARDER_ENDPOINT_PATH "/rest/weightForwarder"
#define WEIGHT_FORWARDER_CONFIG_FILE "/config/weightForwarder.json"

class WeightForwarderState {
 public:
  bool forwardEnabled = false;
  /** off | http | websocket | mqtt */
  String forwardProtocol;
  String forwardHttpUrl;
  String forwardWsHost;
  uint16_t forwardWsPort = 80;
  String forwardWsPath;
  bool forwardWsSsl = false;
  String forwardMqttTopic;
  uint32_t forwardMinIntervalMs = 0;

  static void readConfig(WeightForwarderState& state, JsonObject& root);
  static StateUpdateResult update(JsonObject& root, WeightForwarderState& state);
};

class WeightForwarderService : public StatefulService<WeightForwarderState> {
 public:
  WeightForwarderService(SerialService* serialService,
                         AsyncWebServer* server,
                         SecurityManager* securityManager,
                         AsyncMqttClient* mqttClient,
                         FS* fs);
  void begin();
  void loop();

 private:
  SerialService* _serialService;
  AsyncMqttClient* _mqttClient;

  HttpEndpoint<WeightForwarderState> _httpEndpoint;
  FSPersistence<WeightForwarderState> _fsPersistence;

  WebSocketsClient _wsClient;
  bool _wsEventsBound = false;

  uint32_t _forwardOkCount = 0;
  String _forwardLastError;
  unsigned long _lastForwardAt = 0;
  String _lastForwardedPayload;

  void readStateForEndpoint(WeightForwarderState& state, JsonObject& root);
  void onSerialServiceUpdated(const String& originId);
  void onForwardSettingsChanged();
  void applyWebSocketConnection();
  void disconnectWebSocket();
  void onWsClientEvent(WStype_t type, uint8_t* payload, size_t length);
  void forwardLine(const String& line);
  void forwardHttp(const String& jsonBody);
  void forwardMqtt(const String& jsonBody);
  void forwardWebSocket(const String& jsonBody);
  static String buildForwardJson(const String& lastLine);
};

#endif
