export type ForwardProtocol = 'off' | 'http' | 'websocket' | 'mqtt';

export interface WeightForwarderData {
  forward_enabled: boolean;
  forward_protocol: ForwardProtocol | string;
  forward_http_url: string;
  forward_ws_host: string;
  forward_ws_port: number;
  forward_ws_path: string;
  forward_ws_ssl: boolean;
  forward_mqtt_topic: string;
  forward_min_interval_ms: number;
  forward_ok_count?: number;
  forward_last_error?: string;
}
