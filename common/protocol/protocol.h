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
	PROTO_MSG_ACK = 0x06,
	PROTO_MSG_NACK = 0x15
}proto_msg_type_t;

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

uint16_t proto_encode(const proto_frame_t *frame, uint8_t *out_buf, uint16_t out_max_len);
void proto_parser_init(proto_parser_t *parser);
proto_parse_result_t proto_parser_feed(proto_parser_t *parser, uint8_t byte, proto_frame_t *out_frame);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_H */