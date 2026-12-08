#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>

// Vị trí:   0      1     2     3     4     5 .. (4+LEN)   5+LEN   6+LEN
//        +------+------+-----+------+-----+--------------+-------+------+
// Byte:  | 0xAA | 0x55 | SEQ | TYPE | LEN |   PAYLOAD    | CRC8  | 0x5A |
//        +------+------+-----+------+-----+--------------+-------+------+
//        |<-- Header ->|<----- Vùng tính CRC-8 (3+LEN) ->|       |<-EOF->|

#ifdef __cplusplus
extern "C"{
#endif

#define PROTO_SOF1 0xAAU
#define PROTO_SOF2 0x55U
#define PROTO_EOF 0x5AU
#define PROTO_MAX_PAYLOAD 64U
#define PROTO_OVERHEAD 7U
#define PROTO_MAX_FRAME_SIZE (PROTO_OVERHEAD + PROTO_MAX_PAYLOAD)

typedef enum {
	PROTO_MSG_STUDENT_DATA = 0x01,
	PROTO_MSG_SENSOR_DATA = 0x02,
	PROTO_MSG_CMD_CONTROL = 0x03,
	PROTO_MSG_SENSOR_CONFIG = 0x04,
	PROTO_MSG_ACK = 0x06,
	PROTO_MSG_NACK = 0x15
}proto_msg_type_t;

// Mã lỗi trong payload NACK: [ERR_SEQ][ERR_CODE]
typedef enum {
	PROTO_NACK_CRC = 0x01,
	PROTO_NACK_EOF = 0x02,
	PROTO_NACK_LEN = 0x03,
	PROTO_NACK_INVALID = 0x04, // Payload sai độ dài hoặc giá trị ngoài miền hợp lệ
	PROTO_NACK_FLASH = 0x05    // Ghi Flash thất bại
}proto_nack_code_t;

typedef enum {
	PROTO_PARSE_INCOMPLETE = 0,
	PROTO_PARSE_OK,
	PROTO_PARSE_ERR_LEN,
	PROTO_PARSE_ERR_CRC,
	PROTO_PARSE_ERR_EOF
}proto_parse_result_t;

typedef enum {
	PROTO_STATE_WAIT_SOF1,
	PROTO_STATE_WAIT_SOF2,
	PROTO_STATE_READ_SEQ,
	PROTO_STATE_READ_TYPE,
	PROTO_STATE_READ_LEN,
	PROTO_STATE_READ_PAYLOAD,
	PROTO_STATE_READ_CRC,
	PROTO_STATE_READ_EOF
}proto_state_t;

typedef struct{
	uint8_t seq;
	uint8_t type;
	uint8_t len;
	uint8_t payload[PROTO_MAX_PAYLOAD];
}proto_frame_t;

typedef struct{
	proto_state_t state;
	proto_frame_t frame;
	uint8_t payload_idx;
	uint8_t rx_crc;
}proto_parser_t;

// Payload Giai đoạn 2: đóng gói Little-Endian, fixed-point (xem docs/protocol_spec.md)
#define PROTO_SENSOR_DATA_LEN 13U
#define PROTO_SENSOR_CONFIG_LEN 14U

typedef struct{
	uint16_t ntc_raw;
	int16_t ntc_cal_x100;
	uint16_t ldr_raw;
	uint16_t ldr_pct_x10;
	int16_t dht_temp_x10;
	uint16_t dht_humi_x10;
	uint8_t alarm_flags;
}proto_sensor_data_t;

typedef struct{
	uint16_t period_ms;
	int16_t ntc_gain_x100;
	int16_t ntc_offset_x100;
	int16_t ldr_gain_x100;
	int16_t ldr_offset_x100;
	uint8_t ema_alpha;
	int16_t temp_thresh_x100;
	uint8_t save_flash;
}proto_sensor_config_t;

uint16_t proto_encode(const proto_frame_t *frame, uint8_t *out_buf, uint16_t out_max_len);
void proto_parser_init(proto_parser_t *parser);
proto_parse_result_t proto_parser_feed(proto_parser_t *parser, uint8_t byte, proto_frame_t *out_frame);

// pack: trả số byte đã ghi (0 nếu tham số NULL). unpack: false nếu NULL hoặc len sai.
uint8_t proto_pack_sensor_data(const proto_sensor_data_t *d, uint8_t *out);
bool proto_unpack_sensor_data(const uint8_t *in, uint8_t len, proto_sensor_data_t *d);
uint8_t proto_pack_sensor_config(const proto_sensor_config_t *c, uint8_t *out);
bool proto_unpack_sensor_config(const uint8_t *in, uint8_t len, proto_sensor_config_t *c);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_H */