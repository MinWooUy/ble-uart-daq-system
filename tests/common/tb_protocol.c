#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "crc8.h"
#include "protocol.h"

// Test CRC-8
static void test_crc8(void){
	uint8_t d0 = 0x81;
	uint8_t d[2] = {0x81, 0x8E};
	const uint8_t s[] = "123456789";

    assert(crc8_compute(&d0, 1) == 0x8E);
    assert(crc8_compute(d, 2) == 0x00);
    assert(crc8_compute(s, 9) == 0xF4);
}

// Test encode -> decode
static void test_encode_decode(void){
	const char *text = "23207064:BuiGiaHuy";
	proto_frame_t tx = {0};
	tx.seq = 1;
	tx.type = PROTO_MSG_STUDENT_DATA;
	tx.len = (uint8_t)strlen(text);
	memcpy(tx.payload, text, tx.len);

	uint8_t raw[PROTO_MAX_FRAME_SIZE];
	uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
	assert(raw_len == (uint16_t)(PROTO_OVERHEAD + tx.len));

	proto_parser_t parser;
	proto_frame_t rx = {0};
	proto_parser_init(&parser);

	proto_parse_result_t res = PROTO_PARSE_INCOMPLETE;
	for(uint16_t i = 0; i < raw_len; i++){
		res = proto_parser_feed(&parser, raw[i], &rx);
		if(i < raw_len - 1U){
			assert(res == PROTO_PARSE_INCOMPLETE);
		}
	}
    assert(res == PROTO_PARSE_OK);
    assert(rx.seq == tx.seq);
    assert(rx.type == tx.type);
    assert(rx.len == tx.len);
    assert(memcmp(rx.payload, tx.payload, tx.len) == 0);
}

// Test chen byte rác & bẫy 0xAA 0x55 trước frame thật
static void test_garbage_and_double_sof(void) {
    proto_frame_t tx = {0};
    tx.seq = 2;
    tx.type = PROTO_MSG_ACK;
    tx.len = 1;
    tx.payload[0] = 0x01;

    uint8_t raw[PROTO_MAX_FRAME_SIZE];
    uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));

    uint8_t garbage[] = {0x12, 0xAA, 0x00, 0xAA}; /* Byte cuối là 0xAA dính ngay trước SOF1=0xAA */
    proto_parser_t parser;
    proto_frame_t rx = {0};
    proto_parser_init(&parser);

    for (uint16_t i = 0; i < sizeof(garbage); i++) {
        assert(proto_parser_feed(&parser, garbage[i], &rx) == PROTO_PARSE_INCOMPLETE);
    }

    proto_parse_result_t res = PROTO_PARSE_INCOMPLETE;
    for (uint16_t i = 0; i < raw_len; i++) {
        res = proto_parser_feed(&parser, raw[i], &rx);
    }
    assert(res == PROTO_PARSE_OK);
    assert(rx.seq == 2 && rx.type == PROTO_MSG_ACK && rx.payload[0] == 0x01);
}

/*Test gói không payload (len == 0) */
static void test_zero_payload(void) {
    proto_frame_t tx = {0};
    tx.seq = 3;
    tx.type = PROTO_MSG_CMD_CONTROL;
    tx.len = 0;

    uint8_t raw[PROTO_MAX_FRAME_SIZE];
    uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
    assert(raw_len == PROTO_OVERHEAD);

    proto_parser_t parser;
    proto_frame_t rx = {0};
    proto_parser_init(&parser);

    proto_parse_result_t res = PROTO_PARSE_INCOMPLETE;
    for (uint16_t i = 0; i < raw_len; i++) {
        res = proto_parser_feed(&parser, raw[i], &rx);
    }
    assert(res == PROTO_PARSE_OK && rx.seq == 3 && rx.len == 0);
}

/*Test lật 1 bit dữ liệu -> phải bắt ra lỗi CRC */
static void test_crc_error(void) {
    proto_frame_t tx = {0};
    tx.seq = 4;
    tx.type = PROTO_MSG_STUDENT_DATA;
    tx.len = 3;
    tx.payload[0] = 'A';
    tx.payload[1] = 'B';
    tx.payload[2] = 'C';

    uint8_t raw[PROTO_MAX_FRAME_SIZE];
    uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));

    raw[5] ^= 0x01U; /* Cố tình làm nhiễu 1 bit trong payload */

    proto_parser_t parser;
    proto_frame_t rx = {0};
    proto_parser_init(&parser);

    proto_parse_result_t res = PROTO_PARSE_INCOMPLETE;
    for (uint16_t i = 0; i < raw_len; i++) {
        res = proto_parser_feed(&parser, raw[i], &rx);
    }
    assert(res == PROTO_PARSE_ERR_CRC);
}

/*Test 2 frame dính liền nhau liên tiếp */
static void test_back_to_back(void) {
    proto_frame_t f1 = {.seq = 10, .type = PROTO_MSG_ACK, .len = 1, .payload = {10}};
    proto_frame_t f2 = {.seq = 11, .type = PROTO_MSG_ACK, .len = 1, .payload = {11}};

    uint8_t stream[2 * PROTO_MAX_FRAME_SIZE];
    uint16_t n1 = proto_encode(&f1, stream, sizeof(stream));
    uint16_t n2 = proto_encode(&f2, &stream[n1], (uint16_t)(sizeof(stream) - n1));

    proto_parser_t parser;
    proto_frame_t rx = {0};
    proto_parser_init(&parser);

    int ok_count = 0;
    for (uint16_t i = 0; i < (uint16_t)(n1 + n2); i++) {
        if (proto_parser_feed(&parser, stream[i], &rx) == PROTO_PARSE_OK) {
            ok_count++;
            if (ok_count == 1) assert(rx.seq == 10);
            if (ok_count == 2) assert(rx.seq == 11);
        }
    }
    assert(ok_count == 2);
}

int main(void){
	test_crc8();
    test_encode_decode();
    test_garbage_and_double_sof();
    test_zero_payload();
    test_crc_error();
    test_back_to_back();

    printf("tb_protocol: ALL 6 TESTS PASS\n");
    return 0;
}