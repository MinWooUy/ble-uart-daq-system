#include <NimBLEDevice.h>
#include <string.h>
#include "src/common/protocol/protocol.h"

#define UART_STM32_RX    16
#define UART_STM32_TX    17
#define SEND_INTERVAL_MS 2000UL

static NimBLEScan *pBLEScan = nullptr;
static proto_parser_t rx_parser;
static proto_frame_t rx_frame;
static uint8_t tx_seq = 0;
static unsigned long last_send_ms = 0;

static volatile bool ble_data_ready = false;
static char ble_payload_buf[PROTO_MAX_PAYLOAD + 1];
static int ble_last_rssi = 0;

void send_student_frame(const char *data_str) {
  if (data_str == nullptr) return;

  proto_frame_t tx = {0};
  tx.seq = ++tx_seq;
  tx.type = PROTO_MSG_STUDENT_DATA;

  size_t len = strlen(data_str);
  if (len > PROTO_MAX_PAYLOAD) {
    len = PROTO_MAX_PAYLOAD;
  }
  tx.len = (uint8_t)len;
  memcpy(tx.payload, data_str, tx.len);

  uint8_t raw[PROTO_MAX_FRAME_SIZE];
  uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
  if (raw_len > 0U) {
    Serial2.write(raw, raw_len);
    Serial.printf("[ESP32 TX] SEQ=%u | RSSI=%d dBm | DATA=%s\n", tx.seq, ble_last_rssi, data_str);
  }
}

class MyScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *dev) override {
    if (!dev->haveName()) return;

    String name = dev->getName().c_str();
    if (name.startsWith("SV:") && !ble_data_ready && (millis() - last_send_ms >= SEND_INTERVAL_MS)) {
      last_send_ms = millis();
      String payload = name.substring(3); // Bỏ "SV:" -> còn "<MSSV>:<Name>"
      strncpy(ble_payload_buf, payload.c_str(), PROTO_MAX_PAYLOAD);
      ble_payload_buf[PROTO_MAX_PAYLOAD] = '\0';
      ble_last_rssi = dev->getRSSI();
      snprintf(ble_payload_buf, sizeof(ble_payload_buf), "%s:%d", payload.c_str(), ble_last_rssi);
      ble_data_ready = true;
    }
  }
};

static MyScanCallbacks scanCallbacks;

void process_stm32_rx(void) {
  while (Serial2.available() > 0) {
    uint8_t b = (uint8_t)Serial2.read();
    proto_parse_result_t res = proto_parser_feed(&rx_parser, b, &rx_frame);
    if (res == PROTO_PARSE_OK) {
      if (rx_frame.type == PROTO_MSG_ACK && rx_frame.len >= 1U) {
        Serial.printf("[ESP32 RX] STM32 ACK | ACK_SEQ=%u\n", rx_frame.payload[0]);
      } else if (rx_frame.type == PROTO_MSG_NACK && rx_frame.len >= 2U) {
        Serial.printf("[ESP32 RX] STM32 NACK | ERR_SEQ=%u CODE=%u\n",
                      rx_frame.payload[0], rx_frame.payload[1]);
      } else if (rx_frame.type == PROTO_MSG_SENSOR_DATA) {
        proto_sensor_data_t sd;
        if (proto_unpack_sensor_data(rx_frame.payload, rx_frame.len, &sd)) {
          Serial.printf("[ESP32 RX] SENSOR SEQ=%u | NTC=%.2fC LDR=%.1f%% DHT=%.1fC/%.1f%% alarm=0x%02X\n",
                        rx_frame.seq, sd.ntc_cal_x100 / 100.0f, sd.ldr_pct_x10 / 10.0f,
                        sd.dht_temp_x10 / 10.0f, sd.dht_humi_x10 / 10.0f, sd.alarm_flags);
        }
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, UART_STM32_RX, UART_STM32_TX);

  proto_parser_init(&rx_parser);

  NimBLEDevice::init("");
  pBLEScan = NimBLEDevice::getScan();
  pBLEScan->setScanCallbacks(&scanCallbacks, true);
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(99);
  pBLEScan->setMaxResults(0);
  pBLEScan->start(0, false);

  Serial.println("=== ESP32 MCU1 BLE GATEWAY READY (NimBLE + UART2) ===");
  Serial.printf("Free heap: %u bytes\n", ESP.getFreeHeap());
}

void loop() {
  if (ble_data_ready) {
    send_student_frame(ble_payload_buf);
    ble_data_ready = false;
  }
  process_stm32_rx();
}
