export interface DisplayData {
  line1: string;
  line2: string;
  i2c_address: number;
  /** PCF8574 backpack: true = D4-D7 on P0-P3 (many QAPASS modules); false = YwRobot style */
  pcf8574_alt_layout: boolean;
  backlight: boolean;
  /** PCF8574 backlight pin active-low (enable if the blue LED never lights). */
  backlight_active_low: boolean;

  // Serial bridge fields
  bridge_mode: 'off' | 'websocket' | 'mqtt' | 'ble';
  serial_device_ip: string;
  serial_device_port: number;
  /** Path on Serial ESP for WebSocketTxRx (default /ws/serial). */
  serial_ws_path: string;
  serial_mqtt_topic: string;
  serial_ble_service_uuid: string;
  serial_ble_char_uuid: string;
}

/** Used when GET /rest/display fails (e.g. not logged in) so the UI still renders. */
export const EMPTY_DISPLAY_DATA: DisplayData = {
  line1: 'Weighsoft',
  line2: 'Display ready',
  i2c_address: 0x27,
  pcf8574_alt_layout: false,
  backlight: true,
  backlight_active_low: false,
  bridge_mode: 'off',
  serial_device_ip: '',
  serial_device_port: 80,
  serial_ws_path: '/ws/serial',
  serial_mqtt_topic: '',
  serial_ble_service_uuid: '',
  serial_ble_char_uuid: '',
};
