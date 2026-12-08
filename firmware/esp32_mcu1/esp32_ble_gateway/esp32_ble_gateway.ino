#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <string.h>
#include "src/common/protocol/protocol.h"

#define UART_STM32_RX 16
#define UART_STM32_TX 17
#define SEND_INTERVAL_MS 2000UL

static BLEScan *pBLEScan = nullptr;
static proto_parser_t rx_parser;
static proto_frame_t rx_frame;
static uint8_t tx_seq = 0;
static unsigned long last_send_ms = 0;

void send_student_frame(const char *data_str){
  if(data_str == nullptr) return;

  proto_frame_t tx = {0};
  tx.seq = ++tx_seq;
  tx.type = PROTO_MSG_STUDENT_DATA;
  
  size_t len = strlen(data_str);
  if(len > PROTO_MAX_PAYLOAD){
    len = PROTO_MAX_PAYLOAD;
  }
  tx.len = (uint8_t)len;

  memcpy(tx.payload, data_str, tx.len);

  uint8_t raw[PROTO_MAX_FRAME_SIZE];
  uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
  if(raw_len > 0){
    Serial2.write(raw, raw_len);
    Serial.printf("[ESP32 TX] SEQ=%u | DATA=%s\n", tx.seq, data_str);
  }
}

class MyAdvertisedDeviceCallbacks : public
BLEAdvertisedDeviceCallbacks{
  void onResult(BLEAdvertisedDevice dev) override{
    if(!dev.haveName()){
      return;
    }
    
    String name = dev.getName().c_str();
    if(name.startsWith("SV:") && (millis() - last_send_ms >= SEND_INTERVAL_MS)){
      last_send_ms = millis();
      String payload = name.substring(3); // Bỏ "SV" -> Còn 23207064:BuiGiaHuy
      send_student_frame(payload.c_str());
    }
  } 
};

void process_stm32_rx(void){
  while(Serial2.available() > 0){
    uint8_t b = (uint8_t)Serial2.read();
    proto_parse_result_t res = proto_parser_feed(&rx_parser, b, &rx_frame);
    if(res == PROTO_PARSE_OK){
      if(rx_frame.type == PROTO_MSG_ACK && rx_frame.len >= 1){
        Serial.printf("[ESP32 RX] STM32 ACK | ACK_SEQ=%u", rx_frame.payload[0]);
      }else if(rx_frame.type == PROTO_MSG_NACK && rx_frame.len >= 2){
        Serial.printf("[ESP32 RX] STM32 NACK | ERR_SEQ=%u CODE=%u\n", rx_frame.payload[0], rx_frame.payload[1]);
      }
    }
  }
}

void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, UART_STM32_RX, UART_STM32_TX);
  proto_parser_init(&rx_parser);
  BLEDevice::init("");
  pBLEScan = BLEDevice::getScan();
  pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(99);
  Serial.println("=== ESP32 MCU1 BLE GATEWAY READY ===\n"); 
}

void loop() {
  // put your main code here, to run repeatedly:
  pBLEScan->start(1, false);
  pBLEScan->clearResults();
  process_stm32_rx();
}
