#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include <string.h>
static bool wr(int dev, int reg, int val) {
  uint8_t b[] = {reg, val};
  return !i2c_master_write_to_device(0, dev, b, 2, pdMS_TO_TICKS(5));
}
static bool rd(int dev, uint8_t reg, uint8_t *p, int n) {
  return !i2c_master_write_read_device(0, dev, &reg, 1, p, n, pdMS_TO_TICKS(5));
}
bool pressed(int pin) { return !gpio_get_level(pin); }
static bool pwm_ready, sounding;
#define BUZZ_MODE LEDC_LOW_SPEED_MODE
#define BUZZ_CH LEDC_CHANNEL_0

static void buzzer_init(void) {
  // Preload HIGH before enabling output. Invert the LEDC signal so 0 = HIGH.
  gpio_set_level(BEEP, 1);
  gpio_set_direction(BEEP, GPIO_MODE_OUTPUT);
  ledc_timer_config_t timer = {
    .speed_mode = BUZZ_MODE, .timer_num = LEDC_TIMER_0,
    .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 2000,
    .clk_cfg = LEDC_AUTO_CLK
  };
  ledc_channel_config_t channel = {
    .gpio_num = BEEP, .speed_mode = BUZZ_MODE, .channel = BUZZ_CH,
    .timer_sel = LEDC_TIMER_0, .duty = 0, .flags.output_invert = 1
  };
  esp_err_t rc = ledc_timer_config(&timer);
  if (rc == ESP_OK) rc = ledc_channel_config(&channel);
  pwm_ready = rc == ESP_OK;
  if (!pwm_ready) ESP_LOGE("buzzer", "init: %s", esp_err_to_name(rc));
}

void alarm_set(bool on) {
  gpio_set_level(MOTOR, on);
  if (!pwm_ready || sounding == on) return;
  esp_err_t rc = ledc_set_duty(BUZZ_MODE, BUZZ_CH, on ? 512 : 0);
  if (rc == ESP_OK) rc = ledc_update_duty(BUZZ_MODE, BUZZ_CH);
  if (rc == ESP_OK) sounding = on;
  else {
    ledc_stop(BUZZ_MODE, BUZZ_CH, 0);
    pwm_ready = false;
    ESP_LOGE("buzzer", "PWM stopped: %s", esp_err_to_name(rc));
  }
}
static bool imu, ppg;
static bool configure_ppg(unsigned red, unsigned ir) {
  if (!wr(87, 9, 0x80)) return false;
  vTaskDelay(pdMS_TO_TICKS(5));
  return wr(87, 4, 0) && wr(87, 5, 0) && wr(87, 6, 0) && wr(87, 8, 0) &&
        wr(87, 10, 0x27) && wr(87, 12, red) && wr(87, 13, ir) && wr(87, 9, 3);
}
static bool start_ppg(void) { return configure_ppg(32,32); }
bool optical_drive(unsigned red, unsigned ir) {
  if(red<32 || red>56 || ir<32 || ir>56) return false;
  ppg=configure_ppg(red,ir);
  if(!ppg) ppg=start_ppg();
  else return true;
  return false;
}
void board_init(void) {
  buzzer_init();
  gpio_config_t in = {.mode = GPIO_MODE_INPUT,
                      .pull_up_en = 1,
                      .pin_bit_mask = (1ULL << SOS) | (1ULL << PIN_CANCEL)};
  gpio_config_t out = {.mode = GPIO_MODE_OUTPUT,
                       .pin_bit_mask = (1ULL << MOTOR)};
  ESP_ERROR_CHECK(gpio_config(&in));
  ESP_ERROR_CHECK(gpio_config(&out));
  alarm_set(false);
  i2c_config_t bus = {.mode = I2C_MODE_MASTER,
                      .sda_io_num = SDA,
                      .scl_io_num = SCL,
                      .master.clk_speed = 400000};
  ESP_ERROR_CHECK(i2c_param_config(0, &bus));
  ESP_ERROR_CHECK(i2c_driver_install(0, bus.mode, 0, 0, 0));
  imu = wr(104, 107, 1) && wr(104, 26, 3) && wr(104, 25, 9) && wr(104, 28, 16);
}
void optical_start(void) {
  ppg = start_ppg();
  ESP_LOGI("board", "imu=%d ppg=%d", imu, ppg);
}
bool motion(float a[3]) {
  uint8_t b[6];
  if (!imu || !rd(104, 59, b, 6))
    return false;
  for (int i = 0; i < 3; i++)
    a[i] = (int16_t)(256 * b[2 * i] + b[2 * i + 1]) / 4096.f;
  return true;
}
static uint32_t unpack(uint8_t *b) {
  return ((b[0] & 3) << 16) | (b[1] << 8) | b[2];
}
int optical(uint32_t r[4], uint32_t ir[4], unsigned *fifo_depth) {
  *fifo_depth = 0;
  static unsigned idle;
  uint8_t b[24];
  if (++idle >= 100) {
    idle = 0;
    ppg = start_ppg();
    ESP_LOGW("ppg", "FIFO stalled, restart=%d", ppg);
    return -1;
  }
  if (!ppg) return -1;
  // A failed pointer read consumes no FIFO bytes. Retry on the next poll.
  if (!rd(87, 4, b, 3)) {
    if (idle == 1 || idle == 10) ESP_LOGW("ppg", "FIFO pointer read failed");
    return 0;
  }
  if (b[1]) {
    ESP_LOGW("ppg", "FIFO overflow");
    ppg = start_ppg();
    idle = 0;
    return -1;
  }
  int n = (b[0] - b[2]) & 31;
  if (!n) return 0;
  // The oldest sample's age depends on all unread entries, even when
  // only four are drained in this transaction.
  *fifo_depth = n;
  if (n > 4) n = 4;
  if (!rd(87, 7, b, 6*n)) {
    // A partial data transaction may have consumed samples.
    ESP_LOGW("ppg", "FIFO data read failed, discard window");
    ppg = start_ppg();
    idle = 0;
    return -1;
  }
  idle = 0;
  for (int k=0; k<n; k++) {
    r[k] = unpack(b+6*k);
    ir[k] = unpack(b+6*k+3);
  }
  return n;
}
