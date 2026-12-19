#include "driver/i2c.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "ui.h"
#include <string.h>
static QueueHandle_t mailbox;
static bool write_oled(const uint8_t *b, size_t n) {
  return i2c_master_write_to_device(0, 0x3c, b, n, pdMS_TO_TICKS(12)) == ESP_OK;
}
#include "ssd1306.h"
static void worker(void *unused) {
  View v;
  bool ready = false, on = false, off_confirmed = false;
  for (;;) {
    xQueueReceive(mailbox, &v, portMAX_DELAY);
    if (!v.awake) {
      if (!off_confirmed) {
        uint8_t off[] = {0, 0xae};
        off_confirmed = write_oled(off, 2);
        if (!off_confirmed) {
          ready = false;
          ESP_LOGW("oled", "sleep failed, retry");
          vTaskDelay(pdMS_TO_TICKS(500));
        }
        on = false;
      }
      continue;
    }
    off_confirmed = false;
    render(frame, &v);
    if ((ready || init_panel()) && flush(!ready) &&
        (on || write_oled((uint8_t[]){0, 0xaf}, 2))) {
      ready = on = true;
    } else {
      ready = on = false;
      ESP_LOGW("oled", "I2C 0x3C retry");
      vTaskDelay(pdMS_TO_TICKS(500));
    }
  }
}
void screen_start(void) {
  mailbox = xQueueCreate(1, sizeof(View));
  configASSERT(mailbox);
  BaseType_t result = xTaskCreate(worker, "display", 4096, NULL, 3, NULL);
  ESP_ERROR_CHECK(result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
void screen_submit(const View *v) { xQueueOverwrite(mailbox, v); }
