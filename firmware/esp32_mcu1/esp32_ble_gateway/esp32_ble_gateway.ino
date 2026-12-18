#include <NimBLEDevice.h>
#include <string.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "src/common/protocol/protocol.h"
#include "wifi_secrets.h"

#define UART_STM32_RX 16
#define UART_STM32_TX 17
#define SEND_INTERVAL_MS 2000UL

#define MQTT_HOST "broker.emqx.io"
#define MQTT_PORT 1883

#define TOPIC_STUDENT "khtn/daq_giahuy/student"
#define TOPIC_SENSOR  "khtn/daq_giahuy/sensor"
#define TOPIC_CFG_SET "khtn/daq_giahuy/config/set"
#define TOPIC_CFG_ACK "khtn/daq_giahuy/config/ack"

static NimBLEScan *pBLEScan = nullptr;
static proto_parser_t rx_parser;
static proto_frame_t rx_frame;
static uint8_t tx_seq = 0;
static unsigned long last_send_ms = 0;

static volatile bool ble_data_ready = false;
static char ble_payload_buf[PROTO_MAX_PAYLOAD + 1];
static int ble_last_rssi = 0;

static WiFiClient wifiClient;
static PubSubClient mqttClient(wifiClient);
static unsigned long last_mqtt_retry_ms = 0;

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

class MyScanCallbacks : public
NimBLEScanCallbacks{
  void onResult(const NimBLEAdvertisedDevice *dev) override {
    if (!dev->haveName()) return;
      String name = dev->getName().c_str();
    if (name.startsWith("SV:") && !ble_data_ready && (millis() - last_send_ms >= SEND_INTERVAL_MS)) {
      last_send_ms = millis();
      String payload = name.substring(3);
      strncpy(ble_payload_buf, payload.c_str(), PROTO_MAX_PAYLOAD);
      ble_payload_buf[PROTO_MAX_PAYLOAD] = '\0';
      ble_last_rssi = dev->getRSSI();
      ble_data_ready = true;
    }
  }
};

static MyScanCallbacks scanCallbacks;

void process_stm32_rx(void){
  while(Serial2.available() > 0){
    uint8_t b = (uint8_t)Serial2.read();
    proto_parse_result_t res = proto_parser_feed(&rx_parser, b, &rx_frame);
    if(res == PROTO_PARSE_OK){
      if(rx_frame.type == PROTO_MSG_ACK && rx_frame.len >= 1){
        Serial.printf("[ESP32 RX] STM32 ACK | ACK_SEQ=%u\n", rx_frame.payload[0]);
      }else if(rx_frame.type == PROTO_MSG_NACK && rx_frame.len >= 2){
        Serial.printf("[ESP32 RX] STM32 NACK | ERR_SEQ=%u CODE=%u\n", rx_frame.payload[0], rx_frame.payload[1]);
      }
    }
  }
}

/*
  payload của PubSubClient là mảng byte thô, nên truyền cả (payload, length) vào deserializeJson.
  Toán tử | trong ArduinoJson v7 là giá trị mặc định nếu thiều trường
*/

void mqtt_callback(char *topic, byte *payload, unsigned int length){
  if(strcmp(topic, TOPIC_CFG_SET) != 0) return;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload, length);
  if(err){
    Serial.printf("[MQTT] JSON parse error: %s\n", err.c_str());
    return;
  }

  uint8_t req_id = doc["req_id"] | 0;
  uint16_t period_ms = doc["period_ms"] | 1000;
  float ntc_gain = doc["ntc_gain"] | 1.0f;
  float ntc_offset = doc["ntc_offset"] | 0.0f;
  float ldr_gain = doc["ldr_gain"] | 1.0f;
  float ldr_offset = doc["ldr_offset"] | 0.0f;
  uint8_t ema_alpha = doc["ema_alpha"] | 30;
  float temp_thresh = doc["temp_thresh"] | 35.0f;
  bool save_flash = doc["save_flash"] | false;

  Serial.printf("[MQTT CFG] req=%u period=%u ntc=(%.2f, %.2f), ldr=(%.2f, %.2f), alpha=%u, thresh=%.2f, flash=%d\n", req_id, period_ms, ntc_gain, ntc_offset, ldr_gain, ldr_offset, ema_alpha, temp_thresh, save_flash ? 1 : 0);
}

void mqtt_ensure_connected(void){
  if(WiFi.status() != WL_CONNECTED) return;
  if(mqttClient.connected()) return;
  if(millis() - last_mqtt_retry_ms < 3000UL) return;

  last_mqtt_retry_ms = millis();

  char client_id[32];
  snprintf(client_id, sizeof(client_id), "esp32_daq_%06lx", (unsigned long)(ESP.getEfuseMac() & 0xFFFFFFUL));

  Serial.printf("[MQTT] Connecting as %s... \n", client_id);
  if(mqttClient.connect(client_id)){
    mqttClient.subscribe(TOPIC_CFG_SET);
    Serial.println("[MQTT] Connected & subscribed config/set!");
  }else{
    Serial.printf("[MQTT] Failed, rc=%d\n", mqttClient.state());
  }
}

void mqtt_publish_student(uint8_t seq, const char *data_str, int rssi) {
  if (!mqttClient.connected() || data_str == nullptr) return;

  const char *colon = strchr(data_str, ':');
  if (colon == nullptr || colon == data_str || *(colon + 1) == '\0') return;

  size_t id_len = (size_t)(colon - data_str);
  const char *name_str = colon + 1;

  char json_buf[160];
  snprintf(json_buf, sizeof(json_buf),
           "{\"seq\":%u,\"id\":\"%.*s\",\"name\":\"%s\",\"rssi\":%d}",
           seq, (int)id_len, data_str, name_str, rssi);

  if (mqttClient.publish(TOPIC_STUDENT, json_buf)) {
    Serial.printf("[MQTT TX] %s\n", json_buf);
  }
}

void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setBufferSize(512);
  mqttClient.setCallback(mqtt_callback);

  Serial2.begin(115200, SERIAL_8N1, UART_STM32_RX, UART_STM32_TX);
  
  proto_parser_init(&rx_parser);
  
  NimBLEDevice::init("");
  pBLEScan = NimBLEDevice::getScan();
  pBLEScan->setScanCallbacks(&scanCallbacks, true);
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(50);
  pBLEScan->setMaxResults(0);
  pBLEScan->start(0, false);
  Serial.printf("Free heap: %u bytes\n", ESP.getFreeHeap());
}

void loop() {
  // put your main code here, to run repeatedly:
  mqtt_ensure_connected();
  mqttClient.loop();

  if(ble_data_ready == true){
    Serial.printf("[BLE] RSSI=%d dBm| ", ble_last_rssi);
    send_student_frame(ble_payload_buf);
    mqtt_publish_student(tx_seq, ble_payload_buf, ble_last_rssi);
    ble_data_ready = false;
  }
  process_stm32_rx();
}
