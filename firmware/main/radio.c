#include "access_policy.h"
#include "board.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "policy.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "ui.h"
#include <inttypes.h>
#include <stdatomic.h>
#include <time.h>
void ble_store_config_init(void);
static uint8_t address;
static atomic_int peer = -1;
static atomic_bool indications, secure, online;
static atomic_uint window, passcode;
static atomic_bool advertising, wifi_ready, reconnect, sending;
static atomic_uint wifi_reason, synced_until;
static uint16_t evh, sth, smh;
static uint8_t sample[9] = {1, 0, 255, 255, 255};
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
// Snapshot shared with the authenticated GATT callback.
static Store published;
static bool transport_ready, network_ready;
static void publish_jobs(const Store *d) {
  portENTER_CRITICAL(&lock);
  published = *d;
  portEXIT_CRITICAL(&lock);
}

typedef struct __attribute__((packed)) {
  uint8_t ver;
  uint64_t id;
  uint8_t code;
} Ack;
static QueueHandle_t acks, outbox, results;
static uint32_t seconds(void) { return esp_timer_get_time() / 1000000; }
#include "settings.h"
#include <sys/time.h>
static uint64_t probe_id, alert_id;
static atomic_bool phone_saved;
static atomic_uint probe_until;
static _Atomic(const char *) probe_text;
void track_alert(uint64_t id) {
  portENTER_CRITICAL(&lock);
  alert_id = id;
  phone_saved = false;
  portEXIT_CRITICAL(&lock);
}
static int send_event(const Event *e) {
  int conn = peer;
  if (conn < 0 || !secure || !indications) return -1;
  struct os_mbuf *om = ble_hs_mbuf_from_flat(e, sizeof *e);
  return om ? ble_gatts_indicate_custom(conn, evh, om) : BLE_HS_ENOMEM;
}
// Local diagnostic only. Never enqueue, delegate or transmit over HTTPS.
void phone_test(void) {
  probe_until = seconds()+10;
  if (!secure) { probe_text = "NO BLE LINK"; return; }
  if (!indications) { probe_text = "NO SOS SUB"; return; }
  Event e = {1, 3, 0, time(NULL), 255, 255, 255};
  if (e.epoch < 1700000000) e.epoch = 0;
  esp_fill_random(&e.id, 8);
  portENTER_CRITICAL(&lock);
  probe_id = e.id;
  probe_text = "TEST / WAIT ACK";
  portEXIT_CRITICAL(&lock);
  int rc = send_event(&e);
  if (rc) {
    probe_text = "BLE BUSY / RETRY";
    ESP_LOGW("SOS","test indicate rc=%d",rc);
  }
}
static Settings config = DEFAULT_CONFIG;
static atomic_bool measure, blocked, queued;
void queue_busy(bool b) { queued = b; }
bool pairing(void) { return window > seconds(); }
static char bot[100], recipient[32], fragment[129];
static unsigned part, total, seq, expires, channel;
Settings get_settings(void) {
  portENTER_CRITICAL(&lock);
  Settings copy = config;
  portEXIT_CRITICAL(&lock);
  return copy;
}
bool measure_now(void) { return atomic_exchange(&measure, false); }
void sos_lock(bool active) {
  blocked = active;
  if (active && window) {
    window = 0;
    passcode = 0;
  }
}
static int configure(unsigned op, struct os_mbuf *om) {
  uint8_t p[20];
  unsigned n = OS_MBUF_PKTLEN(om);
  int permit = config_permission(op, secure, blocked, sending, pairing());
  if (permit)
    return permit;
  if (n < 2 || n > 20 || os_mbuf_copydata(om, 0, n, p) || p[0] != 1)
    return 13;
  if (op == 7 && p[1] == 1 && n == 2) {
    measure = true;
    return 0;
  }
  if (op == 7 && p[1] == 3 && n == 6) {
    uint32_t utc;
    memcpy(&utc, p + 2, 4);
    if (utc < 1700000000 || utc > 4102444800u)
      return 128;
    struct timeval tv = {.tv_sec = utc};
    if (settimeofday(&tv, NULL)) return 133;
    synced_until = seconds() + 4;
    ESP_LOGI("sync","BLE clock applied");
    return 0;
  }
  if (op == 6 || (op == 7 && p[1] == 2 && n == 2)) {
    Settings x = DEFAULT_CONFIG;
    if (op == 6) {
      if (n != 6)
        return 13;
      x = (Settings){p[1] + 256 * p[2], p[3] + 256 * p[4], p[5]};
    }
    if (!valid_config(x))
      return 128;
    nvs_handle_t nv;
    if (nvs_open("pulse", NVS_READWRITE, &nv))
      return 129;
    bool ok = !nvs_set_blob(nv, "settings", &x, sizeof x) && !nvs_commit(nv);
    nvs_close(nv);
    if (!ok)
      return 129;
    portENTER_CRITICAL(&lock);
    config = x;
    portEXIT_CRITICAL(&lock);
    return 0;
  }
  if (op < 8 || seconds() >= window || n < 5 || !p[3] || p[3] > 8 ||
      p[2] >= p[3] || memchr(p + 4, 0, n - 4))
    return 128;
  if (!p[2]) {
    memset(fragment, 0, sizeof fragment);
    part = 0;
    seq = p[1];
    total = p[3];
    expires = seconds() + 10;
    channel = op;
  }
  if (channel != op || p[1] != seq || p[2] != part || p[3] != total ||
      seconds() >= expires || (part + 1 < total && n != 20))
    return 128;
  memcpy(fragment + 16 * part, p + 4, n - 4);
  if (++part < total)
    return 0;
  char *split = strchr(fragment, '\n');
  int rc = 128;
  if (split && split != fragment) {
    *split++ = 0;
    if (op == 8 && strlen(fragment) < sizeof bot &&
        strlen(split) < sizeof recipient && *split && strchr(fragment, ':') &&
        strspn(fragment, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopq"
                         "rstuvwxyz_:-") == strlen(fragment) &&
        strspn(split, "0123456789-") == strlen(split)) {
      portENTER_CRITICAL(&lock);
      strcpy(bot, fragment);
      strcpy(recipient, split);
      portEXIT_CRITICAL(&lock);
      rc = 0;
    }
    if (op == 9 && strlen(fragment) <= 32 && strlen(split) >= 8 &&
        strlen(split) <= 63) {
      wifi_config_t w = {0};
      memcpy(w.sta.ssid, fragment, strlen(fragment));
      strcpy((char *)w.sta.password, split);
      w.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
      wifi_ready = false;
      online = false;
      esp_wifi_disconnect();
      esp_err_t result = esp_wifi_set_config(WIFI_IF_STA, &w);
      if (result == ESP_OK) {
        wifi_reason = 0;
        wifi_ready = true;
        reconnect = true;
        rc = 0;
      } else {
        ESP_LOGW("wifi_cfg","set_config: %s",esp_err_to_name(result));
        rc = 134;
      }
    }
  }
  memset(fragment, 0, sizeof fragment);
  return rc;
}

void setup_window(void) {
  if (blocked)
    return;
  window = seconds() + 60;
  passcode = 0;
}
static int access_cb(uint16_t conn, uint16_t handle,
                     struct ble_gatt_access_ctxt *ctx, void *arg) {
  uint8_t b[20] = {1};
  int len = 0;
  portENTER_CRITICAL(&lock);
  Job j = published.count ? published.jobs[0] : (Job){0};
  memcpy(b, sample, 9);
  portEXIT_CRITICAL(&lock);
  switch ((intptr_t)arg) {
  case 6:
  case 7:
  case 8:
  case 9:
    {
      struct ble_gap_conn_desc d;
      if (ble_gap_conn_find(conn,&d) || !d.sec_state.authenticated ||
          !d.sec_state.encrypted || !d.sec_state.bonded) return 130;
      secure = true;
      int result = configure((intptr_t)arg, ctx->om);
      if (result) ESP_LOGW("config","op=%d status=%d pending=%d",(int)(intptr_t)arg,result,(int)queued);
      return result;
    }
  case 1:
    if (!j.e.ver)
      return 0;
    memcpy(b, &j.e, 17);
    len = 17;
    break;
  case 2: {
    Ack a;
    if (OS_MBUF_PKTLEN(ctx->om) != 10 || os_mbuf_copydata(ctx->om, 0, 10, &a))
      return 13;
    if (a.ver == 1 && a.code == 1 && a.id) {
      portENTER_CRITICAL(&lock);
      bool test = a.id == probe_id;
      if (test) {
        probe_id = 0;
        probe_text = "TEST / PHONE SAVED";
      }
      portEXIT_CRITICAL(&lock);
      if (test) { probe_until = seconds()+10; return 0; }
    }
    portENTER_CRITICAL(&lock);
    bool valid = a.ver == 1 && pending_ack(&published, a.id, a.code);
    portEXIT_CRITICAL(&lock);
    if (!valid) {
      ESP_LOGW("SOS","reject ACK id=%016" PRIx64 " code=%u", a.id, a.code);
      return 128;
    }
    if (xQueueSend(acks, &a, 0)) return 0;
    ESP_LOGE("SOS","ACK RAM full id=%016" PRIx64, a.id);
    return 129;
  }
  case 3:
    if (!j.e.ver)
      return 0;
    memcpy(b + 1, &j.e.id, 8);
    b[9] = j.state;
    len = 10;
    break;
  case 4:
    memcpy(b + 1, "SafePulse", 9);
    len = 10;
    break;
  case 5:
    len = 9;
    break;
  }
  return os_mbuf_append(ctx->om, b, len) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
}
#define UUID(n)                                                                \
  BLE_UUID128_DECLARE(1, 0, 0, 0, 0x60, 0, 0x11, 0x98, 0x23, 0x41, 0x93, 0x2f, \
                      n, 0x10, 0xf0, 0x7b)
#define READ_SEC                                                               \
  (BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_READ_AUTHEN)
#define CH(n, f, h)                                                            \
  {.uuid = UUID(n),                                                            \
   .flags = f,                                                                 \
   .access_cb = access_cb,                                                     \
   .arg = (void *)n,                                                           \
   .val_handle = h}
static const struct ble_gatt_svc_def services[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY,
     .uuid = UUID(0),
     .characteristics =
         (struct ble_gatt_chr_def[]){
             CH(1, READ_SEC | BLE_GATT_CHR_F_INDICATE, &evh),
             CH(2,
                BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
                    BLE_GATT_CHR_F_WRITE_AUTHEN,
                NULL),
             CH(3, READ_SEC | BLE_GATT_CHR_F_NOTIFY, &sth),
             CH(4, READ_SEC, NULL),
             CH(5, READ_SEC | BLE_GATT_CHR_F_NOTIFY, &smh),
             CH(6,
                BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
                    BLE_GATT_CHR_F_WRITE_AUTHEN,
                NULL),
             CH(7,
                BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
                    BLE_GATT_CHR_F_WRITE_AUTHEN,
                NULL),
             CH(8,
                BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
                    BLE_GATT_CHR_F_WRITE_AUTHEN,
                NULL),
             CH(9,
                BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
                    BLE_GATT_CHR_F_WRITE_AUTHEN,
                NULL),
             {0}}},
    {0}};
static void advertise(void);
static int gap(struct ble_gap_event *e, void *arg) {
  switch (e->type) {
  case BLE_GAP_EVENT_CONNECT:
    advertising = false;
    if (e->connect.status)
      advertise();
    else {
      peer = e->connect.conn_handle;
      ble_gap_security_initiate(peer);
    }
    break;
  case BLE_GAP_EVENT_DISCONNECT:
    secure = false;
    passcode = 0;
    part = 0;
    memset(fragment, 0, sizeof fragment);
    indications = false;
    peer = -1;
    advertise();
    break;
  case BLE_GAP_EVENT_ENC_CHANGE: {
    struct ble_gap_conn_desc d;
    secure = !e->enc_change.status &&
             !ble_gap_conn_find(e->enc_change.conn_handle, &d) &&
             d.sec_state.authenticated && d.sec_state.encrypted &&
             d.sec_state.bonded;
    if (secure) {
      if (window)
        window = seconds() + 60;
      passcode = 0;
    }
    break;
  }
  case BLE_GAP_EVENT_NOTIFY_TX:
    if (e->notify_tx.indication && e->notify_tx.attr_handle == evh &&
        e->notify_tx.status == BLE_HS_EDONE)
      ESP_LOGI("ble", "ATT confirmed; application ACK independent");
    break;
  case BLE_GAP_EVENT_SUBSCRIBE:
    if (e->subscribe.attr_handle == evh)
      indications = e->subscribe.cur_indicate;
    break;
  case BLE_GAP_EVENT_PASSKEY_ACTION: {
    if (seconds() >= window || e->passkey.params.action != BLE_SM_IOACT_DISP) {
      ble_gap_terminate(peer, BLE_ERR_REM_USER_CONN_TERM);
      break;
    }
    struct ble_sm_io io = {.action = BLE_SM_IOACT_DISP,
                           .passkey = esp_random() % 1000000};
    passcode = io.passkey + 1;
    ble_sm_inject_io(peer, &io);
    break;
  }
  }
  return 0;
}
static void advertise(void) {
  if (ble_hs_id_infer_auto(0, &address))
    return;
  struct ble_hs_adv_fields f = {.flags = 6,
                                .name = (uint8_t *)"SafePulse",
                                .name_len = 9,
                                .name_is_complete = 1};
  struct ble_gap_adv_params p = {.conn_mode = BLE_GAP_CONN_MODE_UND,
                                 .disc_mode = BLE_GAP_DISC_MODE_GEN};
  ble_gap_adv_set_fields(&f);
  advertising =
      ble_gap_adv_start(address, NULL, BLE_HS_FOREVER, &p, gap, NULL) == 0;
}
static void host(void *arg) {
  nimble_port_run();
  nimble_port_freertos_deinit();
}
void publish_sample(uint8_t w, uint8_t h, uint8_t o, uint32_t steps) {
  portENTER_CRITICAL(&lock);
  sample[1] = w;
  sample[3] = h;
  sample[4] = o;
  memcpy(sample + 5, &steps, 4);
  portEXIT_CRITICAL(&lock);
  if (secure)
    ble_gatts_chr_updated(smh);
  static unsigned tick;
  if (++tick % 60 == 0)
    ESP_LOGI("diag", "heap=%u min=%u stack=%u",
             (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size(),
             (unsigned)uxTaskGetStackHighWaterMark(NULL));
  if (window && seconds() >= window) {
    window = 0;
    passcode = 0;
  }
}
static void wifi_event(void *a, esp_event_base_t base, int32_t id, void *b) {
  if (base == IP_EVENT) {
    online = true;
    wifi_reason = 0;
    ESP_LOGI("wifi_cfg","IP acquired");
  } else {
    online = false;
    if (b && wifi_ready) {
      wifi_reason = ((wifi_event_sta_disconnected_t*)b)->reason;
      ESP_LOGW("wifi_cfg","disconnect reason=%u",(unsigned)wifi_reason);
    }
  }
}
typedef struct {
  char data[2048];
  size_t used;
} Reply;
static esp_err_t receive(esp_http_client_event_t *e) {
  if (e->event_id == HTTP_EVENT_ON_DATA) {
    Reply *r = e->user_data;
    if (r->used + e->data_len >= sizeof r->data)
      return ESP_FAIL;
    memcpy(r->data + r->used, e->data, e->data_len);
    r->used += e->data_len;
  }
  return ESP_OK;
}
static bool send_remote(Event e) {
  if (!online || time(NULL) < 1700000000) {
    ESP_LOGW("SOS", "HTTPS deferred: %s", !online ? "Wi-Fi offline" : "time not set");
    return false;
  }
  char token[100], chat[32], url[180], msg[240];
  portENTER_CRITICAL(&lock);
  strcpy(token, bot);
  strcpy(chat, recipient);
  portEXIT_CRITICAL(&lock);
  bool ready = *token && *chat;
  if (!ready) {
    ESP_LOGW("SOS", "HTTPS deferred: missing destination or token");
    return false;
  }
  snprintf(url, sizeof url, "https://api.telegram.org/bot%s/sendMessage",
           token);
  snprintf(msg, sizeof msg, "SafePulse SOS %s #%016" PRIx64 " UTC(s)=%lu pin=?",
           e.kind == 1 ? "FALL" : "MANUAL", e.id, (unsigned long)e.epoch);
  if (e.hr != 255)
    snprintf(msg + strlen(msg), 80, " HR=%d", e.hr);
  if (e.o2 != 255)
    snprintf(msg + strlen(msg), 80, " SpO2=%d%%", e.o2);
  cJSON *obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "chat_id", chat);
  cJSON_AddStringToObject(obj, "text", msg);
  char *body = cJSON_PrintUnformatted(obj);
  cJSON_Delete(obj);
  if (!body)
    return false;
  Reply reply = {0};
  esp_http_client_config_t config = {.url = url,
                                     .crt_bundle_attach = esp_crt_bundle_attach,
                                     .event_handler = receive,
                                     .user_data = &reply,
                                     .timeout_ms = 5000,
                                     .disable_auto_redirect = true};
  esp_http_client_handle_t h = esp_http_client_init(&config);
  bool ok = false;
  if (h) {
    esp_http_client_set_method(h, HTTP_METHOD_POST);
    esp_http_client_set_header(h, "Content-Type", "application/json");
    esp_http_client_set_post_field(h, body, strlen(body));
    esp_err_t rc = esp_http_client_perform(h);
    int status = esp_http_client_get_status_code(h);
    if (rc == ESP_OK && status == 200) {
      cJSON *j = cJSON_Parse(reply.data);
      ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "ok"));
      cJSON_Delete(j);
    }
    if (!ok) ESP_LOGW("SOS", "HTTPS failed: %s status=%d", esp_err_to_name(rc), status);
    esp_http_client_cleanup(h);
  }
  free(body);
  return ok;
}
static void network(void *arg) {
  Event e;
  uint32_t next = 0;
  while (1) {
    if (atomic_exchange(&reconnect,false)) next=0;
    if (wifi_ready && !online && seconds() >= next) {
      esp_err_t rc=esp_wifi_connect();
      if(rc!=ESP_OK) ESP_LOGW("wifi_cfg","connect: %s",esp_err_to_name(rc));
      next = seconds() + 15;
    }
    if (xQueueReceive(outbox, &e, pdMS_TO_TICKS(1000))) {
      sending = true;
      bool ok = send_remote(e);
      sending = false;
      xQueueSend(results, &ok, portMAX_DELAY);
    }
  }
}
void transport_init(void) {
  acks = xQueueCreate(8, sizeof(Ack));
  outbox = xQueueCreate(1, sizeof(Event));
  results = xQueueCreate(1, sizeof(bool));
  if (!acks || !outbox || !results) {
    ESP_LOGE("SOS","transport queues unavailable");
    return;
  }
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.nvs_enable = 0; // Wi-Fi credentials already use WIFI_STORAGE_RAM.
  esp_err_t wifi_rc = esp_wifi_init(&cfg);
  esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                             wifi_event, NULL);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL);
  nvs_handle_t nv;
  if (!nvs_open("pulse", NVS_READONLY, &nv)) {
    size_t n = sizeof config;
    Settings x;
    if (!nvs_get_blob(nv, "settings", &x, &n) && n == sizeof x &&
        valid_config(x))
      config = x;
    nvs_close(nv);
  }
  if (wifi_rc == ESP_OK) wifi_rc = esp_wifi_set_storage(WIFI_STORAGE_RAM);
  if (wifi_rc == ESP_OK) wifi_rc = esp_wifi_set_mode(WIFI_MODE_STA);
  if (wifi_rc == ESP_OK) wifi_rc = esp_wifi_start();
  if (wifi_rc != ESP_OK) ESP_LOGE("wifi_cfg", "startup: %s", esp_err_to_name(wifi_rc));
  esp_sntp_config_t ntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
  esp_netif_sntp_init(&ntp);
  transport_ready = true;
  network_ready = xTaskCreate(network, "https", 12288, NULL, 2, NULL) == pdPASS;
  if (!network_ready) ESP_LOGE("SOS", "network task unavailable");
  esp_err_t rc = nimble_port_init();
  if (rc != ESP_OK) {
    ESP_LOGE("ble", "NimBLE init: %s", esp_err_to_name(rc));
    return;
  }
  ble_svc_gap_init();
  ble_svc_gatt_init();
  ble_svc_gap_device_name_set("SafePulse");
  ble_hs_cfg.sync_cb = advertise;
  ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
  ble_hs_cfg.sm_mitm = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist =
      BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_store_config_init();
  ESP_ERROR_CHECK(ble_gatts_count_cfg(services));
  ESP_ERROR_CHECK(ble_gatts_add_svcs(services));
  nimble_port_freertos_init(host);
}
void transport_tick(Store *d) {
  if (!transport_ready || !d->count) return;
  static uint32_t retry, indicate;
  static bool busy;
  Job *j = d->jobs;
  uint32_t now = seconds();
  publish_jobs(d);
  static unsigned cursor;
  static uint64_t preferred;
  portENTER_CRITICAL(&lock);
  uint64_t latest = alert_id;
  portEXIT_CRITICAL(&lock);
  static uint32_t log_due;
  if (now >= log_due) {
    ESP_LOGI("SOS", "head=%016" PRIx64 " jobs=%u phone_ack=%u remote=%u attempts=%u secure=%d sub=%d",
             j->e.id, d->count, j->ack, j->state, j->attempts, (int)secure, (int)indications);
    log_due = now + 30;
  }
  if (secure && indications && (now >= indicate || preferred != latest)) {
    Job *pending = phone_job(d, preferred != latest ? latest : 0, &cursor);
    if (pending) {
      int rc = send_event(&pending->e);
      if (rc) ESP_LOGW("SOS","indicate rc=%d",rc);
    }
    preferred = latest;
    indicate = now + 3;
  }
  static uint32_t status_due;
  if (secure && (now >= status_due || done(*j))) {
    ble_gatts_chr_updated(sth);
    status_due = now + 3;
  }
  Ack a;
  while (xQueueReceive(acks, &a, 0)) {
    for (unsigned k=0; k<d->count; ++k) {
      if (a.id != d->jobs[k].e.id) continue;
      commit_ack(&d->jobs[k], a.code);
      ESP_LOGI("SOS","ACK id=%016" PRIx64 " code=%u state=%u", a.id, a.code, d->jobs[k].state);
      if (a.code == 1) {
        portENTER_CRITICAL(&lock);
        if (alert_id == a.id) phone_saved = true;
        portEXIT_CRITICAL(&lock);
        indicate = 0;
      }
      break;
    }
  }
  // Late ACKs can complete a non-head without disturbing the HTTPS owner.
  bool removed_head = false;
  for (unsigned i = d->count; i-- > 0;) {
    if (!done(d->jobs[i])) continue;
    ESP_LOGI("SOS", "complete id=%016" PRIx64, d->jobs[i].e.id);
    remove_job(d, i);
    if (!i) removed_head = true;
  }
  publish_jobs(d);
  if (removed_head) {
    retry = indicate = 0;
    return;
  }
  static uint32_t switched;
  if (!busy && d->count > 1 && now - switched >= 8 &&
      (j->state || now < retry)) {
    rotate(d);
    switched = now;
    retry = indicate = 0;
    return;
  }
  if (j->state)
    return;
  bool ok;
  if (busy && xQueueReceive(results, &ok, 0)) {
    busy = false;
    retry = now + remote_result(j, ok);
    ESP_LOGI("SOS", "HTTPS id=%016" PRIx64 " ok=%d attempts=%u", j->e.id, ok, j->attempts);
  } else if (!busy && may_delegate(*j, secure))
    j->state = 2;
  else if (!busy && now >= retry) {
    if (network_ready) busy = xQueueSend(outbox, &j->e, 0);
    else retry = now + remote_result(j, false);
  }
}

void link_status(View *v) {
  v->subscribed = indications;
  v->saved = phone_saved;
  if (seconds() < probe_until) v->probe = probe_text;
  v->wifi = online;
  v->wifi_reason = wifi_reason;
  v->clock_ack = seconds() < synced_until;
  if (v->clock_ack) v->awake = true;
  v->connecting = wifi_ready && !online && !wifi_reason;
  v->ble = secure;
  v->advertising = advertising;
  v->pending = queued;
  unsigned now = seconds(), end = window;
  if (end > now && v->page < PAGES) {
    v->page = CONFIG;
    v->seconds = end - now;
    v->key = passcode;
    v->awake = true;
  }
}
