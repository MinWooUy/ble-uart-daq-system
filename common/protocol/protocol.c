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