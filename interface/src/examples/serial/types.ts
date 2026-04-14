export interface SerialState {
  last_line: string;
  baud_rate: number;
  uart_rx_pin?: number;
  uart_tx_pin?: number;
}
