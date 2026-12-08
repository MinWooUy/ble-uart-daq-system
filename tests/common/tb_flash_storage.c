#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "flash_storage.h"

/* ---- Giả lập Flash STM32F1 trên RAM ----
 * - Xóa page -> toàn 0xFF; chỉ ghi được halfword vào ô đang là 0xFFFF (ngược lại lỗi PGERR như chip thật).
 * - power_budget: số thao tác xóa/ghi còn được phép; hết thì "mất điện" -> thao tác sau không có hiệu lực. */
#define EMU_BASE 0x0800F800UL
#define EMU_PAGE 1024U

static uint8_t emu_mem[EMU_PAGE];
static int power_budget = -1; /* -1 = không giới hạn */
static int erase_count = 0;

static bool power_ok(void){
	if(power_budget == 0) return false;
	if(power_budget > 0) power_budget--;
	return true;
}

static bool emu_erase(uint32_t addr){
	assert(addr == EMU_BASE);
	if(!power_ok()) return false;
	memset(emu_mem, 0xFF, sizeof(emu_mem));
	erase_count++;
	return true;
}

static bool emu_program_u16(uint32_t addr, uint16_t value){
	uint32_t off = addr - EMU_BASE;
	assert((off & 1U) == 0U && off + 1U < EMU_PAGE);
	if(!power_ok()) return false;
	if(emu_mem[off] != 0xFF || emu_mem[off + 1U] != 0xFF) return false; /* PGERR */
	emu_mem[off] = (uint8_t)(value & 0xFFU);
	emu_mem[off + 1U] = (uint8_t)(value >> 8);
	return true;
}

static void emu_read(uint32_t addr, uint8_t *dst, uint16_t len){
	memcpy(dst, &emu_mem[addr - EMU_BASE], len);
}

static const flash_storage_if_t emu_if = {EMU_BASE, emu_erase, emu_program_u16, emu_read};

static void emu_reset(void){
	memset(emu_mem, 0xFF, sizeof(emu_mem));
	power_budget = -1;
	erase_count = 0;
	flash_storage_init(&emu_if);
}

static const proto_sensor_config_t CFG_A = {1000, 100, 0, 100, 0, 30, 4000, 1};
static const proto_sensor_config_t CFG_B = {500, 105, -250, 98, 12, 60, 3500, 1};

/* So sánh mọi trường trừ save_flash (cờ này không lưu) */
static bool cfg_equal(const proto_sensor_config_t *x, const proto_sensor_config_t *y){
	return x->period_ms == y->period_ms && x->ntc_gain_x100 == y->ntc_gain_x100 &&
	       x->ntc_offset_x100 == y->ntc_offset_x100 && x->ldr_gain_x100 == y->ldr_gain_x100 &&
	       x->ldr_offset_x100 == y->ldr_offset_x100 && x->ema_alpha == y->ema_alpha &&
	       x->temp_thresh_x100 == y->temp_thresh_x100;
}

/* Flash trống (0xFF) hoặc chưa init -> load trả false để main dùng cấu hình mặc định */
static void test_empty_and_uninit(void){
	proto_sensor_config_t r;
	emu_reset();
	assert(!flash_storage_load(&r));

	flash_storage_init(NULL);
	assert(!flash_storage_load(&r));
	assert(!flash_storage_save(&CFG_A));
}

/* Lưu rồi đọc lại (mô phỏng rút điện cắm lại: chỉ còn nội dung emu_mem) */
static void test_save_load(void){
	proto_sensor_config_t r;
	emu_reset();
	assert(flash_storage_save(&CFG_A));
	assert(flash_storage_load(&r));
	assert(cfg_equal(&r, &CFG_A) && r.save_flash == 0);

	assert(flash_storage_save(&CFG_B));
	assert(flash_storage_load(&r) && cfg_equal(&r, &CFG_B));
}

/* Lưu lại đúng giá trị cũ (kể cả chỉ khác save_flash) -> không xóa page */
static void test_same_value_no_erase(void){
	proto_sensor_config_t a2 = CFG_A;
	emu_reset();
	assert(flash_storage_save(&CFG_A));
	erase_count = 0;
	a2.save_flash = 0;
	assert(flash_storage_save(&CFG_A));
	assert(flash_storage_save(&a2));
	assert(erase_count == 0);
}

/* Cắt điện sau k thao tác khi đang ghi đè CFG_A bằng CFG_B (1 xóa + 10 halfword = 11 thao tác):
 * k = 0      -> chưa kịp xóa, còn CFG_A
 * k = 1..10  -> đã xóa nhưng magic (ghi cuối) chưa có -> load false, dùng mặc định
 * k >= 11    -> ghi xong CFG_B
 * Không bao giờ được trả về cấu hình rác. */
static void test_power_cut(void){
	for(int k = 0; k <= 12; k++){
		proto_sensor_config_t r;
		emu_reset();
		assert(flash_storage_save(&CFG_A));

		power_budget = k;
		bool saved = flash_storage_save(&CFG_B);
		power_budget = -1;

		bool loaded = flash_storage_load(&r);
		if(k == 0){
			assert(!saved && loaded && cfg_equal(&r, &CFG_A));
		}else if(k <= 10){
			assert(!saved && !loaded);
		}else{
			assert(saved && loaded && cfg_equal(&r, &CFG_B));
		}

		/* Có điện lại: lưu tiếp bình thường */
		assert(flash_storage_save(&CFG_B));
		assert(flash_storage_load(&r) && cfg_equal(&r, &CFG_B));
	}
}

/* Lật 1 bit trong vùng cfg -> CRC bắt được */
static void test_corrupt_bit(void){
	proto_sensor_config_t r;
	emu_reset();
	assert(flash_storage_save(&CFG_A));
	emu_mem[4] ^= 0x01U; /* byte đầu của cfg[] (sau magic 4 byte) */
	assert(!flash_storage_load(&r));
}

int main(void){
	assert(sizeof(flash_config_record_t) == 20U);

	test_empty_and_uninit();
	test_save_load();
	test_same_value_no_erase();
	test_power_cut();
	test_corrupt_bit();

	printf("tb_flash_storage: ALL 5 TESTS PASS\n");
	return 0;
}
