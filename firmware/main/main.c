#include "policy.h"
#include "board.h"
#include "core.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "radio.h"
#include "settings.h"
#include "ui.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <inttypes.h>
static Core c = {.hr = 255, .oxygen = 255};
static Store db;
static QueueHandle_t events;
static atomic_uint steps, day;
static atomic_bool storage_error, queue_full, ram_full;
static nvs_handle_t nv;
static bool writable;
static StaticQueue_t event_queue;
static uint8_t event_bytes[8 * sizeof(Event)];

static esp_err_t restore(Store *out) {
  esp_err_t rc = nvs_flash_init();
  if (rc != ESP_OK) {
    ESP_LOGE("store", "init: %s (no erase)", esp_err_to_name(rc));
    return rc;
  }
  rc = nvs_open("pulse", NVS_READWRITE, &nv);
  if (rc != ESP_OK) {
    ESP_LOGE("store", "open pulse: %s", esp_err_to_name(rc));
    return rc;
  }
  Store tmp = {0};
  size_t size = sizeof tmp;
  rc = nvs_get_blob(nv, "queue1", &tmp, &size);
  if (rc == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
  if (rc == ESP_OK && (size != sizeof tmp || tmp.count > 16))
    rc = ESP_ERR_INVALID_SIZE;
  if (rc == ESP_OK) {
    for (unsigned i = 0; i < tmp.count; ++i) {
      const Job *j = &tmp.jobs[i];
      if (j->e.ver != 1 || !j->e.id || j->state > 3 || j->ack > 1 || j->attempts > 8)
        rc = ESP_ERR_INVALID_RESPONSE;
    }
  }
  if (rc != ESP_OK) {
    ESP_LOGE("store", "read queue1: %s size=%u count=%u; preserving blob",
             esp_err_to_name(rc), (unsigned)size, tmp.count);
    nvs_close(nv);
    return rc;
  }
  *out = tmp;
  return ESP_OK;
}

static bool save(void) {
  const char *op = "set_blob";
  esp_err_t rc = nvs_set_blob(nv, "queue1", &db, sizeof db);
  if (rc == ESP_OK) {
    op = "commit";
    rc = nvs_commit(nv);
  }
  if (rc != ESP_OK) {
    ESP_LOGE("store", "%s queue1: %s jobs=%u RAM=%u; retry in 5s",
             op, esp_err_to_name(rc), db.count, (unsigned)uxQueueMessagesWaiting(events));
    storage_error = true;
    return false;
  }
  if (atomic_exchange(&storage_error, false)) ESP_LOGI("store", "queue1 recovered");
  return true;
}

static void storage(void *arg) {
  unsigned ticks = 0, retry = 0;
  Store last = db;
  while (1) {
    Event e;
    if (db.count < 16 && xQueueReceive(events, &e, 0)) {
      db.jobs[db.count++] = (Job){.e = e};
      db.steps = steps;
      db.day = day;
      ESP_LOGI("SOS", "accepted id=%016" PRIx64 " jobs=%u", e.id, db.count);
    }
    if (++ticks >= 3000 || db.day != day) {
      ticks = 0;
      db.steps = steps;
      db.day = day;
    }
    // A failed commit can leave an uncertain flash image. Force a retry
    // even if an ACK subsequently restores the previous in-memory contents.
    if (retry) --retry;
    if (writable && !retry && (storage_error || !same_store(&last, &db))) {
      if (save()) last = db;
      else retry = 50;
    }
    if (db.count) transport_tick(&db);
    unsigned waiting = uxQueueMessagesWaiting(events);
    queue_busy(db.count != 0 || waiting);
    bool full = db.count == 16;
    if (atomic_exchange(&queue_full, full) != full)
      ESP_LOGW("SOS", "queue %s jobs=%u RAM=%u", full ? "full" : "available",
               db.count, waiting);
    ram_full = uxQueueSpacesAvailable(events) == 0;
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void app_main(void) {
  board_init();
  for (unsigned attempt = 0; attempt < 3 && !writable; ++attempt) {
    if (attempt) vTaskDelay(pdMS_TO_TICKS(100));
    writable = restore(&db) == ESP_OK;
  }
  storage_error = !writable;
  if (!writable) ESP_LOGE("store", "RAM only until reboot; pending SOS not durable");
  ESP_LOGI("store", "restored %u jobs", db.count);
  steps = c.steps = db.steps;
  day = db.day;
  events = xQueueCreateStatic(8, sizeof(Event), event_bytes, &event_queue);
  configASSERT(events);
  screen_start();
  // Fixed OLED demo only. BLE and SOS still report unknown battery.
  const View boot = {.page=HOME, .awake=true, .battery=85, .hr=255, .oxygen=255};
  screen_submit(&boot);
  transport_init();
  bool store_ready = xTaskCreate(storage, "store", 6144, NULL, 2, NULL) == pdPASS;
  if (!store_ready) {
    ram_full = true;
    ESP_LOGE("SOS", "storage task unavailable");
  }
  setenv("TZ", "ICT-7", 1);
  tzset();
  optical_start();
  TickType_t wake = xTaskGetTickCount();
  uint32_t last = 0, manual = 0, back = 0;
  const uint32_t alarm_ms = 10000;
  unsigned page = 0;
  uint32_t awake = 0, next = 0;
  bool consumed = false, dropped = false;
  uint32_t ui_time = 0, started = esp_timer_get_time() / 1000;
  bool diagnostic = pressed(PIN_CANCEL);
  ESP_LOGI("steps", "restored=%lu day=%lu", (unsigned long)c.steps,
           (unsigned long)day);
  vTaskPrioritySet(NULL, 5);
  unsigned raw_red=0, raw_ir=0;
  uint32_t stats_at = started;
  uint32_t result_at=0;
  unsigned drive_r=32, drive_i=32, failed=0, settle=0;
  bool tried=false;
  unsigned received=0, peak=0, gaps=0, lost_contact=0, requests=0;
  while (1) {
    uint32_t t = esp_timer_get_time() / 1000;
    float a[3];
    uint32_t red[4], ir[4];
    Settings cfg = get_settings();
    c.threshold = cfg.impact / 100.f;
    if (measure_now()) {
      // A request bypasses the interval between measurements. An active
      // acquisition already satisfies it, even if Android repeats the command.
      next = t;
      ++requests;
    }
    unsigned depth;
    int samples = optical(red, ir, &depth);
    if (depth > peak) peak = depth;
    if (samples < 0) {
      drive_r=drive_i=32;
      failed=settle=0;
      c.quality = NULL;
      c.n = c.contact = c.wear = 0;
      c.hr = c.oxygen = 255;
      raw_red = raw_ir = 0;
    }
    for (int k=0; k<samples; k++) {
      raw_red = red[k];
      raw_ir = ir[k];
      if(settle) { --settle; continue; }
      bool was_on = c.wear == 2;
      int before = c.n;
      const char *before_quality = c.quality;
      // FIFO entries are ordered oldest first. Preserve the 40 ms gap
      // check for real discontinuities, not delays in servicing the FIFO.
      uint32_t sample_at = t - (depth - 1u - (unsigned)k) * PPG_SAMPLE_MS;
      if (before && sample_at - c.lastPPG > 40) ++gaps;
      ppg_sample(&c, sample_at, red[k], ir[k]);
      ++received;
      if ((before || before_quality) && !c.n && !c.quality) ++lost_contact;
      unsigned nr=drive_r, ni=drive_i;
      if(c.wear==1) { tried=false; failed=0; nr=ni=32; }
      if(raw_red>=240000 || raw_ir>=240000) nr=ni=32;
      if (!c.quality) failed=0;
      if (before==799 && c.quality && (c.n==0 || c.n==600)) {
        // Only try a second exposure after two failed HR estimates.
        // Use the highest retained DC levels to leave headroom for motion.
        if(c.hr!=255) failed=0;
        else if(++failed>=2 && !tried && nr==32 && ni==32) {
          tried=true;
          unsigned high_r=raw_red,high_i=raw_ir;
          for(int j=0;j<150;j++) {
            if(c.red[j]>high_r) high_r=(unsigned)c.red[j];
            if(c.ir[j]>high_i) high_i=(unsigned)c.ir[j];
          }
          if(high_r>2000 && high_r<140000) nr=4800000u/high_r;
          if(high_i>20000 && high_i<140000) ni=4800000u/high_i;
          if(nr>56) nr=56;
          if(ni>56) ni=56;
        } else if(failed>=3 && (drive_r!=32 || drive_i!=32)) nr=ni=32;
        result_at=t;
        if (t-awake < cfg.timeout*1000UL && !before_quality) awake=t;
        ESP_LOGI("PPG","%s RMS=%u REP=%u",c.quality,c.rms,c.repeat);
      }
      if(nr!=drive_r || ni!=drive_i) {
        bool changed=optical_drive(nr,ni);
        drive_r=changed ? nr : 32;
        drive_i=changed ? ni : 32;
        // Hardware FIFO has been flushed. Drop remaining prefetched samples
        // and a quarter second of settling, never mix different LED levels.
        settle=25; failed=0; next=t;
        c.n=0; c.skipped=0; c.quality=NULL;
        c.hr=c.oxygen=255;
        if(t-awake < cfg.timeout*1000UL) awake=t;
        break;
      }
      if (!was_on && c.wear == 2) next = awake = t;
      if (c.hr == 255 || c.oxygen == 255) next = t;
      if ((int32_t)(t-next)<0) c.n = 0;
      else if (before == 799 && !c.n && c.hr != 255 && c.oxygen != 255)
        next = t + (cfg.period - 8) * 1000;
    }
    if (t - stats_at >= 5000) {
      ESP_LOGI("ppg", "dt=%lu samples=%u peak_fifo=%u gaps=%u contact_resets=%u "
               "requests=%u wear=%u contact=%d red=%u ir=%u progress=%d/800",
               (unsigned long)(t-stats_at), received, peak, gaps, lost_contact,
               requests, c.wear, c.contact, raw_red, raw_ir, c.n);
      stats_at = t;
      received = peak = gaps = lost_contact = requests = 0;
    }
    bool ok = motion(a);
    c.inhibit = manual || c.fall;
    if (ok)
      acceleration(&c, t, a);
    bool cancel = pressed(PIN_CANCEL);
    bool counting = c.fall;
    int kind = buttons(&c, t, pressed(SOS), cancel);
    sos_lock(kind || c.fall || manual || c.active);
    if (cancel || pressed(SOS) || manual || c.fall ||
        (ok && a[2] > 1.45f))
      awake = t;
    bool show = pairing() || t - awake < cfg.timeout * 1000UL;
    if (cancel) {
      if (!back)
        back = t;
      if (counting || manual || c.held || c.active || kind || diagnostic)
        consumed = true;
      // FN silences a dispatched alarm, never retracts a queued SOS.
      if (manual && (int32_t)(back - (manual - alarm_ms)) > 0 && t - back >= 50) manual = 0;
      if (!consumed && t - back >= 3000) {
        setup_window();
        consumed = true;
      }
    } else {
      if (back && !consumed && t - back >= 50 && t - back < 3000 && !counting &&
          !manual && !kind && !pairing())
      {
        if (page == RAW && t-back >= 1500) phone_test();
        else page = (page + 1) % PAGES;
      }
      back = 0;
      consumed = false;
    }
    if (diagnostic && (t - started >= 6000 || counting || kind))
      diagnostic = false;
    if (kind) {
      Event e = {1, kind, 0, time(NULL), 255, c.hr, c.oxygen};
      if (e.epoch < 1700000000)
        e.epoch = 0;
      do { esp_fill_random(&e.id, 8); } while (!e.id);
      dropped = !store_ready || !xQueueSend(events, &e, 0);
      if (dropped) {
        ram_full = true;
        ESP_LOGE("SOS", "RAM full or store offline; NOT queued id=%016" PRIx64, e.id);
      } else {
        track_alert(e.id);
      }
      manual = t + alarm_ms;
      if (!manual) manual = 1; // Zero is the idle sentinel.
    }
    if (manual && (int32_t)(t - manual) >= 0)
      manual = 0;
    uint32_t phase = manual ? t - (manual - alarm_ms) : t;
    alarm_set((c.fall || manual) && phase % 500 < 250);
    if (t - ui_time >= 80 || kind) {
      ui_time = t;
      time_t now = time(NULL);
      View v = {.red_drive=drive_r,.ir_drive=drive_i,.page = page, .red=raw_red, .ir=raw_ir, .samples=(c.quality && t-result_at<700) ? 800 : c.n, .quality=c.quality,
                .holding=c.hold && !c.held ? 3-(t-c.hold)/1000 : 0,
                .hr = c.hr,
                .oxygen = c.oxygen,
                .wear = c.wear,
                .imu = ok,
                .battery = 85,
                .synced = now > 1700000000,
                .awake = show || kind || diagnostic,
                .storage_error = storage_error,
                .queue_full = queue_full,
                .ram_full = ram_full,
                .dropped = dropped,
                .measuring = c.n > 1};
      if (page==WAVE && c.quality) {
        v.correlation=c.correlation;
        v.rms=c.rms;
        v.repeat=c.repeat;
        memcpy(v.trace,c.trace,sizeof v.trace);
      }
      if (v.synced) {
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(v.clock, sizeof v.clock, "%H:%M", &tm);
        strftime(v.date, sizeof v.date, "%d/%m/%Y", &tm);
        unsigned d = (now + 25200) / 86400;
        if (day && day != d)
          c.steps = 0;
        day = d;
      }
      steps = c.steps;
      v.steps = c.steps;
      if (c.fall) {
        v.page = COUNTDOWN;
        v.seconds = (c.deadline - t + 999) / 1000;
      } else if (manual)
        v.page = ALERT;
      else if (diagnostic)
        v.page = BORDER + (t - started) / 2000;
      link_status(&v);
      screen_submit(&v);
    }
    if (t - last >= 500) {
      last = t;
      publish_sample(c.wear, c.hr, c.oxygen, c.steps);
      if (!ok)
        ESP_LOGW("imu", "missing");
    }
    if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS(10))) {
      vTaskDelay(1);
      wake = xTaskGetTickCount();
    }
  }
}
