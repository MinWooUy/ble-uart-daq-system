#include <string.h>
#include "protocol.h"
#include "crc8.h"

uint16_t proto_encode(const proto_frame_t *frame, uint8_t *out_buf, uint16_t out_max_len){
	if(frame == NULL || out_buf == NULL || frame->len > PROTO_MAX_PAYLOAD) return 0;

	uint16_t total_len = (uint16_t)(PROTO_OVERHEAD + frame->len);
	if(out_max_len < total_len){
		return 0;
	}

	out_buf[0] = PROTO_SOF1;
	out_buf[1] = PROTO_SOF2;
	out_buf[2] = frame->seq;
	out_buf[3] = frame->type;
	out_buf[4] = frame->len;

	if(frame->len > 0){
		// len: Tổng số byte,
		// out_buf[5]: đích,
		// payload: nguồn
		memcpy(&out_buf[5], frame->payload, frame->len); // Sao chép theo từng byte
	}
	
	out_buf[5 + frame->len] = crc8_compute(&out_buf[2], (uint16_t)(3U + frame->len));
	out_buf[6 + frame->len] = PROTO_EOF;
	
	return total_len;
}

void proto_parser_init(proto_parser_t *parser){
	if(parser == NULL) return;
	memset(parser, 0, sizeof(*parser));
	parser->state = PROTO_STATE_WAIT_SOF1;
}

proto_parse_result_t proto_parser_feed(proto_parser_t *parser, uint8_t byte, proto_frame_t *out_frame){
	if(parser == NULL) return PROTO_PARSE_INCOMPLETE;

	switch(parser->state){
		case PROTO_STATE_WAIT_SOF1:
			if(byte == PROTO_SOF1){
				parser->state = PROTO_STATE_WAIT_SOF2;
			}
			break;

		case PROTO_STATE_WAIT_SOF2:{
			if(byte == PROTO_SOF2){
				parser->state = PROTO_STATE_READ_SEQ;
			}else if(byte == PROTO_SOF1){
				parser->state = PROTO_STATE_WAIT_SOF2;
			}else{
				parser->state = PROTO_STATE_WAIT_SOF1;
			}
			break;
		}
		
		case PROTO_STATE_READ_SEQ:
			parser->frame.seq = byte;
			parser->state = PROTO_STATE_READ_TYPE;
			break;

		case PROTO_STATE_READ_TYPE:
			parser->frame.type = byte;
			parser->state = PROTO_STATE_READ_LEN;
			break;

		case PROTO_STATE_READ_LEN:{
			if(byte > PROTO_MAX_PAYLOAD){
				parser->state = PROTO_STATE_WAIT_SOF1;
				return PROTO_PARSE_ERR_LEN;
			}

			parser->frame.len = byte;
			parser->payload_idx = 0;

			if(byte == 0){
				parser->state = PROTO_STATE_READ_CRC;
			}else{
				parser->state = PROTO_STATE_READ_PAYLOAD;
			}
			break;
		}

		case PROTO_STATE_READ_PAYLOAD:
			parser->frame.payload[parser->payload_idx++] = byte;
			if(parser->payload_idx >= parser->frame.len){
				parser->state = PROTO_STATE_READ_CRC;
			};

			break;

		case PROTO_STATE_READ_CRC:
			parser->rx_crc = byte;
			parser->state = PROTO_STATE_READ_EOF;
			break;

		case PROTO_STATE_READ_EOF:{
			parser->state = PROTO_STATE_WAIT_SOF1;
			
			if(byte != PROTO_EOF){
				return PROTO_PARSE_ERR_EOF;
			}

			uint8_t crc_buf[3 + PROTO_MAX_PAYLOAD];
			crc_buf[0] = parser->frame.seq;
			crc_buf[1] = parser->frame.type;
			crc_buf[2] = parser->frame.len;

			if(parser->frame.len > 0){
				memcpy(&crc_buf[3], parser->frame.payload, parser->frame.len);
			}

			if(parser->rx_crc != crc8_compute(crc_buf, 3U + parser->frame.len)){
				return PROTO_PARSE_ERR_CRC;
			}
			
			if(out_frame != NULL){
				*out_frame = parser->frame;
			}
			
			return PROTO_PARSE_OK;
			break;
		}

		default:
			parser->state = PROTO_STATE_WAIT_SOF1;
			break;
	}

	return PROTO_PARSE_INCOMPLETE;
}

// Ghi/đọc 16-bit Little-Endian: byte thấp trước, không phụ thuộc padding struct
static uint8_t *put_u16(uint8_t *p, uint16_t v){
	p[0] = (uint8_t)(v & 0xFFU);
	p[1] = (uint8_t)((v >> 8) & 0xFFU);
	return p + 2;
}

static uint16_t get_u16(const uint8_t *p){
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

uint8_t proto_pack_sensor_data(const proto_sensor_data_t *d, uint8_t *out){
	if(d == NULL || out == NULL) return 0;

	uint8_t *p = out;
	p = put_u16(p, d->ntc_raw);
	p = put_u16(p, (uint16_t)d->ntc_cal_x100);
	p = put_u16(p, d->ldr_raw);
	p = put_u16(p, d->ldr_pct_x10);
	p = put_u16(p, (uint16_t)d->dht_temp_x10);
	p = put_u16(p, d->dht_humi_x10);
	*p = d->alarm_flags;

	return (uint8_t)PROTO_SENSOR_DATA_LEN;
}

bool proto_unpack_sensor_data(const uint8_t *in, uint8_t len, proto_sensor_data_t *d){
	if(in == NULL || d == NULL || len != PROTO_SENSOR_DATA_LEN) return false;

	d->ntc_raw = get_u16(&in[0]);
	d->ntc_cal_x100 = (int16_t)get_u16(&in[2]);
	d->ldr_raw = get_u16(&in[4]);
	d->ldr_pct_x10 = get_u16(&in[6]);
	d->dht_temp_x10 = (int16_t)get_u16(&in[8]);
	d->dht_humi_x10 = get_u16(&in[10]);
	d->alarm_flags = in[12];

	return true;
}

uint8_t proto_pack_sensor_config(const proto_sensor_config_t *c, uint8_t *out){
	if(c == NULL || out == NULL) return 0;

	uint8_t *p = out;
	p = put_u16(p, c->period_ms);
	p = put_u16(p, (uint16_t)c->ntc_gain_x100);
	p = put_u16(p, (uint16_t)c->ntc_offset_x100);
	p = put_u16(p, (uint16_t)c->ldr_gain_x100);
	p = put_u16(p, (uint16_t)c->ldr_offset_x100);
	*p++ = c->ema_alpha;
	p = put_u16(p, (uint16_t)c->temp_thresh_x100);
	*p = c->save_flash;

	return (uint8_t)PROTO_SENSOR_CONFIG_LEN;
}

bool proto_unpack_sensor_config(const uint8_t *in, uint8_t len, proto_sensor_config_t *c){
	if(in == NULL || c == NULL || len != PROTO_SENSOR_CONFIG_LEN) return false;

	c->period_ms = get_u16(&in[0]);
	c->ntc_gain_x100 = (int16_t)get_u16(&in[2]);
	c->ntc_offset_x100 = (int16_t)get_u16(&in[4]);
	c->ldr_gain_x100 = (int16_t)get_u16(&in[6]);
	c->ldr_offset_x100 = (int16_t)get_u16(&in[8]);
	c->ema_alpha = in[10];
	c->temp_thresh_x100 = (int16_t)get_u16(&in[11]);
	c->save_flash = in[13];

	return true;
}

// Kiểm tra [N] đầu payload và tổng độ dài = 1 + N x item_size
static bool chan_count_ok(const uint8_t *in, uint8_t len, uint8_t item_size){
	if(in == NULL || len < 1U) return false;
	uint8_t n = in[0];
	return n >= 1U && n <= PROTO_MAX_CHANNELS && len == (uint8_t)(1U + n * item_size);
}

uint8_t proto_pack_sensor_desc(const proto_chan_desc_t *d, uint8_t n, uint8_t *out){
	if(d == NULL || out == NULL || n < 1U || n > PROTO_MAX_CHANNELS) return 0;

	uint8_t *p = out;
	*p++ = n;
	for(uint8_t i = 0; i < n; i++){
		*p++ = d[i].ch_id;
		*p++ = d[i].driver;
		*p++ = d[i].pin;
		*p++ = d[i].quantity;
		*p++ = (uint8_t)d[i].scale_exp;
		memcpy(p, d[i].name, PROTO_CHAN_NAME_LEN);
		p += PROTO_CHAN_NAME_LEN;
	}
	return (uint8_t)(p - out);
}

bool proto_unpack_sensor_desc(const uint8_t *in, uint8_t len, proto_chan_desc_t *d, uint8_t *n){
	if(d == NULL || n == NULL || !chan_count_ok(in, len, PROTO_CHAN_DESC_SIZE)) return false;

	*n = in[0];
	const uint8_t *p = &in[1];
	for(uint8_t i = 0; i < *n; i++){
		d[i].ch_id = p[0];
		d[i].driver = p[1];
		d[i].pin = p[2];
		d[i].quantity = p[3];
		d[i].scale_exp = (int8_t)p[4];
		memcpy(d[i].name, &p[5], PROTO_CHAN_NAME_LEN);
		p += PROTO_CHAN_DESC_SIZE;
	}
	return true;
}

uint8_t proto_pack_sensor_values(const proto_chan_value_t *v, uint8_t n, uint8_t *out){
	if(v == NULL || out == NULL || n < 1U || n > PROTO_MAX_CHANNELS) return 0;

	uint8_t *p = out;
	*p++ = n;
	for(uint8_t i = 0; i < n; i++){
		*p++ = v[i].ch_id;
		*p++ = v[i].status;
		p = put_u16(p, (uint16_t)v[i].value);
	}
	return (uint8_t)(p - out);
}

bool proto_unpack_sensor_values(const uint8_t *in, uint8_t len, proto_chan_value_t *v, uint8_t *n){
	if(v == NULL || n == NULL || !chan_count_ok(in, len, PROTO_CHAN_VALUE_SIZE)) return false;

	*n = in[0];
	const uint8_t *p = &in[1];
	for(uint8_t i = 0; i < *n; i++){
		v[i].ch_id = p[0];
		v[i].status = p[1];
		v[i].value = (int16_t)get_u16(&p[2]);
		p += PROTO_CHAN_VALUE_SIZE;
	}
	return true;
}