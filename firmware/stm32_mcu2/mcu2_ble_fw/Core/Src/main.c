/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "uart2_driver.h"
#include "protocol.h"
#include "flash_storage.h"
#include "sensor_driver.h"
#include "sensor_calc.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define ENABLE_LOOPBACK_TEST 0
#define CFG_FLASH_ADDR 0x0800F800UL // 2 KB cuối Flash, linker đã giảm FLASH còn 62K
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;

TIM_HandleTypeDef htim2;

UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
static proto_parser_t proto_parser;
static proto_frame_t rx_frame;
static uint8_t tx_seq = 0;
static uint32_t last_tick = 0;

// Cấu hình mặc định khi Flash trống/hỏng (period 2000 ms giữ nguyên nhịp LED như Giai đoạn 1)
static const proto_sensor_config_t CFG_DEFAULT = {
	.period_ms = 2000, .ntc_gain_x100 = 100, .ntc_offset_x100 = 0,
	.ldr_gain_x100 = 100, .ldr_offset_x100 = 0, .ema_alpha = 30,
	.temp_thresh_x100 = 4000, .save_flash = 0
};
static proto_sensor_config_t g_cfg;
static uint8_t g_alarm = 0; // alarm_flags của mẫu cảm biến gần nhất
static uint8_t desc_countdown = 0; // 0 = gửi SENSOR_DESC ở mẫu kế tiếp (ngay mẫu đầu sau boot)
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM2_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void pc_console_print(const char *msg){
	HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)strlen(msg), 100);
}

void send_ack(uint8_t ack_seq){
	proto_frame_t f1 = {0};
	f1.seq = ack_seq;
	f1.type = PROTO_MSG_ACK;
	f1.len = 1;
	f1.payload[0]= ack_seq;

	uint8_t raw[PROTO_MAX_FRAME_SIZE];
	uint16_t raw_len = proto_encode(&f1, raw, sizeof(raw));

	if(raw_len > 0){
		uart2_send_bytes(raw, raw_len);
	}
}

void send_nack(uint8_t nack_seq, uint8_t err_code){
	proto_frame_t f1 = {0};
	f1.seq = nack_seq;
	f1.type = PROTO_MSG_NACK;
	f1.len = 2;
	f1.payload[0]= nack_seq;
	f1.payload[1]= err_code;

	uint8_t raw[PROTO_MAX_FRAME_SIZE];
	uint16_t raw_len = proto_encode(&f1, raw, sizeof(raw));

	if(raw_len > 0){
		uart2_send_bytes(raw, raw_len);
	}
}

// Đổi kết quả parser sang mã lỗi NACK theo docs/protocol_spec.md
static uint8_t nack_code_from(proto_parse_result_t res){
	switch(res){
		case PROTO_PARSE_ERR_CRC: return PROTO_NACK_CRC;
		case PROTO_PARSE_ERR_EOF: return PROTO_NACK_EOF;
		case PROTO_PARSE_ERR_LEN: return PROTO_NACK_LEN;
		default: return PROTO_NACK_INVALID;
	}
}

/* ---- Flash nội: hàm nền tảng cho common/storage/flash_storage ----
 * Xóa page mất 20-40 ms, CPU đứng trong lúc đó (kể cả ngắt USART2)
 * -> chỉ ghi khi nhận SENSOR_CONFIG có save_flash == 1, không ghi định kỳ. */
static bool stm32_flash_erase(uint32_t addr){
	FLASH_EraseInitTypeDef erase = {0};
	uint32_t page_err = 0;
	erase.TypeErase = FLASH_TYPEERASE_PAGES;
	erase.PageAddress = addr;
	erase.NbPages = 1;

	HAL_FLASH_Unlock();
	HAL_StatusTypeDef st = HAL_FLASHEx_Erase(&erase, &page_err);
	HAL_FLASH_Lock();
	return st == HAL_OK;
}

static bool stm32_flash_program_u16(uint32_t addr, uint16_t value){
	HAL_FLASH_Unlock();
	HAL_StatusTypeDef st = HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, addr, value);
	HAL_FLASH_Lock();
	return st == HAL_OK;
}

static void stm32_flash_read(uint32_t addr, uint8_t *dst, uint16_t len){
	memcpy(dst, (const void *)addr, len);
}

static const flash_storage_if_t stm32_flash_if = {
	CFG_FLASH_ADDR, stm32_flash_erase, stm32_flash_program_u16, stm32_flash_read
};

// Miền giá trị hợp lệ (gain 0.01..10.00, alpha 1..100 %, ngưỡng -40..125 °C)
static bool cfg_is_valid(const proto_sensor_config_t *c){
	return c->period_ms >= 100U && c->period_ms <= 60000U &&
	       c->ntc_gain_x100 >= 1 && c->ntc_gain_x100 <= 1000 &&
	       c->ldr_gain_x100 >= 1 && c->ldr_gain_x100 <= 1000 &&
	       c->ema_alpha >= 1U && c->ema_alpha <= 100U &&
	       c->temp_thresh_x100 >= -4000 && c->temp_thresh_x100 <= 12500 &&
	       c->save_flash <= 1U;
}

static void print_cfg(const char *tag, const proto_sensor_config_t *c){
	char buf[128];
	snprintf(buf, sizeof(buf), "%s period=%u ntc=%d/%d ldr=%d/%d alpha=%u thresh=%d\r\n", tag,
	         c->period_ms, c->ntc_gain_x100, c->ntc_offset_x100, c->ldr_gain_x100, c->ldr_offset_x100,
	         c->ema_alpha, c->temp_thresh_x100);
	pc_console_print(buf);
}

// Boot: Flash hợp lệ thì nạp, trống/hỏng/ngoài miền thì dùng mặc định
static void cfg_load_at_boot(void){
	flash_storage_init(&stm32_flash_if);
	if(flash_storage_load(&g_cfg) && cfg_is_valid(&g_cfg)){
		print_cfg("[CFG] FLASH", &g_cfg);
	}else{
		g_cfg = CFG_DEFAULT;
		print_cfg("[CFG] DEFAULT", &g_cfg);
	}
}

// Nhận SENSOR_CONFIG: kiểm tra -> áp dụng -> ghi Flash (nếu save_flash) -> ACK; lỗi thì NACK
static void handle_sensor_config(const proto_frame_t *f){
	proto_sensor_config_t c;
	if(!proto_unpack_sensor_config(f->payload, f->len, &c) || !cfg_is_valid(&c)){
		pc_console_print("[CFG] INVALID\r\n");
		send_nack(f->seq, PROTO_NACK_INVALID);
		return;
	}

	g_cfg = c;
	if(c.save_flash == 1U && !flash_storage_save(&c)){
		pc_console_print("[CFG] FLASH WRITE FAIL\r\n");
		send_nack(f->seq, PROTO_NACK_FLASH);
		return;
	}

	print_cfg(c.save_flash ? "[CFG] SET+SAVED" : "[CFG] SET", &g_cfg);
	send_ack(f->seq);
}

// In số fixed-point: fmt_fixed(buf, n, -1234, 100) -> "-12.34"; scale 10 -> 1 chữ số thập phân
static void fmt_fixed(char *buf, size_t n, int32_t v, int32_t scale){
	const char *sign = (v < 0) ? "-" : "";
	if(v < 0) v = -v;
	if(scale == 100){
		snprintf(buf, n, "%s%ld.%02ld", sign, (long)(v / scale), (long)(v % scale));
	}else{
		snprintf(buf, n, "%s%ld.%01ld", sign, (long)(v / scale), (long)(v % scale));
	}
}

static void print_sensor(const proto_sensor_data_t *d){
	char t[12], l[12], dt[12], dh[12], buf[160];
	fmt_fixed(t, sizeof(t), d->ntc_cal_x100, 100);
	fmt_fixed(l, sizeof(l), d->ldr_pct_x10, 10);
	fmt_fixed(dt, sizeof(dt), d->dht_temp_x10, 10);
	fmt_fixed(dh, sizeof(dh), d->dht_humi_x10, 10);
	snprintf(buf, sizeof(buf), "[SENSOR] NTC raw=%u T=%sC | LDR raw=%u L=%s%% | DHT T=%sC H=%s%% | alarm=0x%02X\r\n",
	         d->ntc_raw, t, d->ldr_raw, l, dt, dh, d->alarm_flags);
	pc_console_print(buf);
}

// Gửi PROTO_MSG_SENSOR_DATA (13 byte LE) sang ESP32, không chờ ACK
static void send_sensor_data(const proto_sensor_data_t *d){
	proto_frame_t f = {0};
	f.seq = ++tx_seq;
	f.type = PROTO_MSG_SENSOR_DATA;
	f.len = proto_pack_sensor_data(d, f.payload);

	uint8_t raw[PROTO_MAX_FRAME_SIZE];
	uint16_t raw_len = proto_encode(&f, raw, sizeof(raw));
	if(raw_len > 0U){
		uart2_send_bytes(raw, raw_len);
	}
}

/* ---- Frame tự mô tả: App PC đọc SENSOR_DESC để biết có cảm biến gì, chân nào ----
 * Đổi chân/thêm cảm biến: sửa bảng này + sensor_driver.c (và .ioc nếu cần) rồi build lại.
 * App không cần sửa gì, tự nhận bảng mới qua DESC. Thứ tự phải khớp channel_values(). */
#define DESC_EVERY_N_SAMPLES 10U // Gửi lại DESC định kỳ để App mở sau vẫn nhận được
#define RSSI_TIMEOUT_MS 10000U   // Quá 10 s không thấy thiết bị BLE nào thì kênh RSSI báo status lỗi

static const proto_chan_desc_t CH_TABLE[] = {
	{1, PROTO_DRV_ANALOG,  PROTO_PIN(0, 0), PROTO_QTY_TEMP_C,    -2, "NTC"},   // PA0, °C x100
	{2, PROTO_DRV_ANALOG,  PROTO_PIN(0, 1), PROTO_QTY_LIGHT_PCT, -1, "LDR"},   // PA1, % x10
	{3, PROTO_DRV_DHT11,   PROTO_PIN(1, 0), PROTO_QTY_TEMP_C,    -1, "DHT_T"}, // PB0, °C x10
	{4, PROTO_DRV_DHT11,   PROTO_PIN(1, 0), PROTO_QTY_HUMI_PCT,  -1, "DHT_H"}, // PB0, % x10
	{5, PROTO_DRV_VIRTUAL, 0,               PROTO_QTY_DBM,        0, "RSSI"}   // Từ STUDENT_DATA của ESP32, dBm
};

static int16_t g_rssi = 0;
static uint32_t g_rssi_tick = 0;
static bool g_rssi_valid = false;

// ESP32 gửi "<MSSV>:<Name>:<RSSI>": lấy số sau dấu ':' cuối. Payload cũ không có RSSI thì bỏ qua.
static void update_rssi(const char *data){
	const char *p = strrchr(data, ':');
	if(p == NULL || p[1] == '\0') return;
	char *end;
	long v = strtol(p + 1, &end, 10);
	if(*end != '\0' || v < -127 || v > 20) return;

	g_rssi = (int16_t)v;
	g_rssi_tick = HAL_GetTick();
	g_rssi_valid = true;
}
#define CH_COUNT ((uint8_t)(sizeof(CH_TABLE) / sizeof(CH_TABLE[0])))

static void send_frame(uint8_t type, const uint8_t *payload, uint8_t len){
	proto_frame_t f = {0};
	f.seq = ++tx_seq;
	f.type = type;
	f.len = len;
	memcpy(f.payload, payload, len);

	uint8_t raw[PROTO_MAX_FRAME_SIZE];
	uint16_t raw_len = proto_encode(&f, raw, sizeof(raw));
	if(raw_len > 0U){
		uart2_send_bytes(raw, raw_len);
	}
}

static void send_channel_desc(void){
	uint8_t p[PROTO_MAX_PAYLOAD];
	uint8_t len = proto_pack_sensor_desc(CH_TABLE, CH_COUNT, p);
	if(len > 0U) send_frame(PROTO_MSG_SENSOR_DESC, p, len);
}

// Giá trị đã hiệu chuẩn + lọc, status lấy từ alarm_flags (NTC hở/chập, DHT11 lỗi)
static void send_channel_values(const proto_sensor_data_t *d){
	uint8_t ntc_st = (d->alarm_flags & SENSOR_ALARM_NTC_FAULT) ? 1U : 0U;
	uint8_t dht_st = (d->alarm_flags & SENSOR_ALARM_DHT_ERR) ? 1U : 0U;
	uint8_t rssi_st = (!g_rssi_valid || HAL_GetTick() - g_rssi_tick > RSSI_TIMEOUT_MS) ? 1U : 0U;
	proto_chan_value_t v[] = {
		{1, ntc_st, d->ntc_cal_x100},
		{2, 0U, (int16_t)d->ldr_pct_x10},
		{3, dht_st, d->dht_temp_x10},
		{4, dht_st, (int16_t)d->dht_humi_x10},
		{5, rssi_st, g_rssi}
	};
	uint8_t p[PROTO_MAX_PAYLOAD];
	uint8_t len = proto_pack_sensor_values(v, CH_COUNT, p);
	if(len > 0U) send_frame(PROTO_MSG_SENSOR_DATA_V2, p, len);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */
  uart2_driver_init();
  proto_parser_init(&proto_parser);
  pc_console_print("\r\n=== STM32 MCU2 READY ===\r\n");
  cfg_load_at_boot();
  sensor_driver_init();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	  uint8_t rx_byte = 0;
	  while(uart2_read_byte(&rx_byte)){
		  proto_parse_result_t res;
		  res = proto_parser_feed(&proto_parser, rx_byte, &rx_frame);

		  if(res == PROTO_PARSE_OK){
			  char log_buf[128];
			  if(rx_frame.type == PROTO_MSG_STUDENT_DATA){
				  char data_str[PROTO_MAX_PAYLOAD + 1];
				  memcpy(data_str, rx_frame.payload, rx_frame.len);
				  data_str[rx_frame.len] = '\0';
				  update_rssi(data_str);

				  snprintf(log_buf, sizeof(log_buf), "[STUDENT] SEQ=%u | DATA=%s\r\n", rx_frame.seq, data_str);
				  pc_console_print(log_buf);
				  send_ack(rx_frame.seq);
			  }else if(rx_frame.type == PROTO_MSG_SENSOR_CONFIG){
				  handle_sensor_config(&rx_frame);
			  }else if(rx_frame.type == PROTO_MSG_ACK && rx_frame.len >= 1u){
				  snprintf(log_buf, sizeof(log_buf), "[ACK RX] ACK_SEQ=%u\r\n", rx_frame.payload[0]);
				  pc_console_print(log_buf);
			  }
		  }else if(res != PROTO_PARSE_INCOMPLETE){
			  char err_buf[64];
			  snprintf(err_buf, sizeof(err_buf), "[PARSE ERR] code=%d\r\n", (int)res);
			  pc_console_print(err_buf);
			  send_nack(proto_parser.frame.seq, nack_code_from(res));
		  }
	  }

	  // Lấy mẫu cảm biến theo g_cfg.period_ms: gửi SENSOR_DATA sang ESP32 + in log PC Console
	  proto_sensor_data_t sd;
	  if(sensor_task(&g_cfg, &sd)){
		  g_alarm = sd.alarm_flags;
		  if(desc_countdown == 0U){
			  send_channel_desc();
			  desc_countdown = DESC_EVERY_N_SAMPLES;
		  }
		  desc_countdown--;
		  send_sensor_data(&sd);
		  send_channel_values(&sd);
		  print_sensor(&sd);
	  }

	  // Nhịp Non-blocking: LED nháy 1000 ms, nháy nhanh 100 ms khi NTC vượt ngưỡng + tự gửi frame test khi bật Loopback
	  uint32_t led_ms = (g_alarm & SENSOR_ALARM_NTC_HIGH) ? 100U : 1000U;
	  if(HAL_GetTick() - last_tick >= led_ms){
		  last_tick = HAL_GetTick();
		  HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);

#if ENABLE_LOOPBACK_TEST
		  const char *sample = "23207064: BuiGiaHuy";
		  proto_frame_t tx = {0};
		  tx.seq = ++tx_seq;
		  tx.type = PROTO_MSG_STUDENT_DATA;
		  tx.len = (uint8_t)strlen(sample);
		  memcpy(tx.payload, sample, tx.len);

		  uint8_t raw[PROTO_MAX_FRAME_SIZE];
		  uint16_t raw_len = proto_encode(&tx, raw, sizeof(raw));
		  if(raw_len > 0U){
			  uart2_send_bytes(raw, raw_len);
		  }
#endif
	  }
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Common config
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 1;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_0;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 71;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 65535;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  LL_USART_InitTypeDef USART_InitStruct = {0};

  LL_GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* Peripheral clock enable */
  LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_USART2);

  LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_GPIOA);
  /**USART2 GPIO Configuration
  PA2   ------> USART2_TX
  PA3   ------> USART2_RX
  */
  GPIO_InitStruct.Pin = LL_GPIO_PIN_2;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_ALTERNATE;
  GPIO_InitStruct.Speed = LL_GPIO_SPEED_FREQ_HIGH;
  GPIO_InitStruct.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
  LL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = LL_GPIO_PIN_3;
  GPIO_InitStruct.Mode = LL_GPIO_MODE_FLOATING;
  LL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /* USART2 interrupt Init */
  NVIC_SetPriority(USART2_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(),0, 0));
  NVIC_EnableIRQ(USART2_IRQn);

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  USART_InitStruct.BaudRate = 115200;
  USART_InitStruct.DataWidth = LL_USART_DATAWIDTH_8B;
  USART_InitStruct.StopBits = LL_USART_STOPBITS_1;
  USART_InitStruct.Parity = LL_USART_PARITY_NONE;
  USART_InitStruct.TransferDirection = LL_USART_DIRECTION_TX_RX;
  USART_InitStruct.HardwareFlowControl = LL_USART_HWCONTROL_NONE;
  USART_InitStruct.OverSampling = LL_USART_OVERSAMPLING_16;
  LL_USART_Init(USART2, &USART_InitStruct);
  LL_USART_ConfigAsyncMode(USART2);
  LL_USART_Enable(USART2);
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */
  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(DHT11_GPIO_Port, DHT11_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : DHT11_Pin */
  GPIO_InitStruct.Pin = DHT11_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(DHT11_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
