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

/*Test pack/unpack SENSOR_DATA: đúng 13 byte, Little-Endian, giữ dấu số âm */
static void test_sensor_data_pack(void) {
    proto_sensor_data_t d = {.ntc_raw = 0x0ABC, .ntc_cal_x100 = -1234, .ldr_raw = 4095,
                             .ldr_pct_x10 = 1000, .dht_temp_x10 = -50, .dht_humi_x10 = 655, .alarm_flags = 0x01};
    uint8_t buf[PROTO_MAX_PAYLOAD];
    assert(proto_pack_sensor_data(&d, buf) == PROTO_SENSOR_DATA_LEN);
    assert(buf[0] == 0xBC && buf[1] == 0x0A); /* byte thấp trước */
    assert(buf[12] == 0x01);

    proto_sensor_data_t r = {0};
    assert(proto_unpack_sensor_data(buf, PROTO_SENSOR_DATA_LEN, &r));
    assert(r.ntc_raw == d.ntc_raw && r.ntc_cal_x100 == d.ntc_cal_x100 && r.ldr_raw == d.ldr_raw);
    assert(r.ldr_pct_x10 == d.ldr_pct_x10 && r.dht_temp_x10 == d.dht_temp_x10);
    assert(r.dht_humi_x10 == d.dht_humi_x10 && r.alarm_flags == d.alarm_flags);

    assert(!proto_unpack_sensor_data(buf, PROTO_SENSOR_DATA_LEN - 1U, &r)); /* sai độ dài */
    assert(proto_pack_sensor_data(NULL, buf) == 0);
}

/*Test pack/unpack SENSOR_CONFIG: đúng 14 byte, vị trí từng trường theo protocol_spec.md */
static void test_sensor_config_pack(void) {
    proto_sensor_config_t c = {.period_ms = 0x1234, .ntc_gain_x100 = 100, .ntc_offset_x100 = -200,
                               .ldr_gain_x100 = 150, .ldr_offset_x100 = 5, .ema_alpha = 30,
                               .temp_thresh_x100 = 4000, .save_flash = 1};
    uint8_t buf[PROTO_MAX_PAYLOAD];
    assert(proto_pack_sensor_config(&c, buf) == PROTO_SENSOR_CONFIG_LEN);
    assert(buf[0] == 0x34 && buf[1] == 0x12);
    assert(buf[4] == 0x38 && buf[5] == 0xFF); /* -200 = 0xFF38 */
    assert(buf[10] == 30);                    /* ema_alpha */
    assert(buf[11] == 0xA0 && buf[12] == 0x0F); /* 4000 = 0x0FA0 */
    assert(buf[13] == 1);                     /* save_flash */

    proto_sensor_config_t r = {0};
    assert(proto_unpack_sensor_config(buf, PROTO_SENSOR_CONFIG_LEN, &r));
    assert(r.period_ms == c.period_ms && r.ntc_gain_x100 == c.ntc_gain_x100);
    assert(r.ntc_offset_x100 == c.ntc_offset_x100 && r.ldr_gain_x100 == c.ldr_gain_x100);
    assert(r.ldr_offset_x100 == c.ldr_offset_x100 && r.ema_alpha == c.ema_alpha);
    assert(r.temp_thresh_x100 == c.temp_thresh_x100 && r.save_flash == c.save_flash);

    assert(!proto_unpack_sensor_config(buf, PROTO_SENSOR_CONFIG_LEN + 1U, &r));
    assert(!proto_unpack_sensor_config(NULL, PROTO_SENSOR_CONFIG_LEN, &r));
}

/*Test SENSOR_CONFIG đi trọn vòng: pack -> encode -> parser -> unpack */
static void test_sensor_config_over_frame(void) {
    proto_sensor_config_t c = {.period_ms = 500, .ntc_gain_x100 = 100, .ntc_offset_x100 = 200,
                               .ldr_gain_x100 = 100, .ldr_offset_x100 = 0, .ema_alpha = 50,
                               .temp_thresh_x100 = 3500, .save_flash = 1};
    proto_frame_t tx = {0};
    tx.seq = 20;
    tx.type = PROTO_MSG_SENSOR_CONFIG;
    tx.len = proto_pack_sensor_config(&c, tx.payload);

    uint8_t raw[PROTO_MAX_FRAME_SIZE];
    uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
    assert(raw_len == PROTO_OVERHEAD + PROTO_SENSOR_CONFIG_LEN);

    proto_parser_t parser;
    proto_frame_t rx = {0};
    proto_parser_init(&parser);
    proto_parse_result_t res = PROTO_PARSE_INCOMPLETE;
    for (uint16_t i = 0; i < raw_len; i++) {
        res = proto_parser_feed(&parser, raw[i], &rx);
    }
    assert(res == PROTO_PARSE_OK && rx.type == PROTO_MSG_SENSOR_CONFIG);

    proto_sensor_config_t r = {0};
    assert(proto_unpack_sensor_config(rx.payload, rx.len, &r));
    assert(r.period_ms == 500 && r.ntc_offset_x100 == 200 && r.temp_thresh_x100 == 3500 && r.save_flash == 1);
}

/*Test SENSOR_DESC: 1 + N x 11 byte, đúng vị trí trường, chặn N = 0 / N > MAX / sai độ dài */
static void test_sensor_desc_pack(void) {
    proto_chan_desc_t d[2] = {
        {.ch_id = 1, .driver = PROTO_DRV_ANALOG, .pin = PROTO_PIN(0, 0), .quantity = PROTO_QTY_TEMP_C, .scale_exp = -2, .name = "NTC"},
        {.ch_id = 3, .driver = PROTO_DRV_DHT11, .pin = PROTO_PIN(1, 0), .quantity = PROTO_QTY_HUMI_PCT, .scale_exp = -1, .name = "DHT_H"}
    };
    uint8_t buf[PROTO_MAX_PAYLOAD];
    uint8_t len = proto_pack_sensor_desc(d, 2, buf);
    assert(len == 1U + 2U * PROTO_CHAN_DESC_SIZE);
    assert(buf[0] == 2 && buf[1] == 1 && buf[2] == PROTO_DRV_ANALOG && buf[3] == 0x00);
    assert(buf[5] == 0xFE);                        /* scale_exp -2 */
    assert(buf[6] == 'N' && buf[9] == 0);          /* tên đệm 0 */
    assert(buf[12] == 3 && buf[14] == 0x10);       /* kênh 2: PB0 */

    proto_chan_desc_t r[PROTO_MAX_CHANNELS];
    uint8_t n = 0;
    assert(proto_unpack_sensor_desc(buf, len, r, &n) && n == 2);
    assert(r[0].scale_exp == -2 && r[1].quantity == PROTO_QTY_HUMI_PCT);
    assert(memcmp(r[1].name, "DHT_H", 5) == 0);

    assert(!proto_unpack_sensor_desc(buf, (uint8_t)(len - 1U), r, &n));
    assert(proto_pack_sensor_desc(d, 0, buf) == 0);
    assert(proto_pack_sensor_desc(d, PROTO_MAX_CHANNELS + 1U, buf) == 0);
    buf[0] = PROTO_MAX_CHANNELS + 1U;
    assert(!proto_unpack_sensor_desc(buf, len, r, &n));
}

/*Test SENSOR_DATA_V2 đi trọn vòng frame: giữ ID, status, số âm */
static void test_sensor_values_over_frame(void) {
    proto_chan_value_t v[3] = {{1, 0, 3341}, {3, 1, -50}, {4, 0, 690}};
    proto_frame_t tx = {0};
    tx.seq = 30;
    tx.type = PROTO_MSG_SENSOR_DATA_V2;
    tx.len = proto_pack_sensor_values(v, 3, tx.payload);
    assert(tx.len == 1U + 3U * PROTO_CHAN_VALUE_SIZE);
    assert(tx.payload[3] == 0x0D && tx.payload[4] == 0x0D); /* 3341 = 0x0D0D LE */

    uint8_t raw[PROTO_MAX_FRAME_SIZE];
    uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
    proto_parser_t parser;
    proto_frame_t rx = {0};
    proto_parser_init(&parser);
    proto_parse_result_t res = PROTO_PARSE_INCOMPLETE;
    for (uint16_t i = 0; i < raw_len; i++) {
        res = proto_parser_feed(&parser, raw[i], &rx);
    }
    assert(res == PROTO_PARSE_OK && rx.type == PROTO_MSG_SENSOR_DATA_V2);

    proto_chan_value_t r[PROTO_MAX_CHANNELS];
    uint8_t n = 0;
    assert(proto_unpack_sensor_values(rx.payload, rx.len, r, &n) && n == 3);
    assert(r[0].ch_id == 1 && r[0].value == 3341);
    assert(r[1].status == 1 && r[1].value == -50);
    assert(r[2].ch_id == 4 && r[2].value == 690);
}

int main(void){
	test_crc8();
    test_encode_decode();
    test_garbage_and_double_sof();
    test_zero_payload();
    test_crc_error();
    test_back_to_back();
    test_sensor_data_pack();
    test_sensor_config_pack();
    test_sensor_config_over_frame();
    test_sensor_desc_pack();
    test_sensor_values_over_frame();

    printf("tb_protocol: ALL 11 TESTS PASS\n");
    return 0;
}