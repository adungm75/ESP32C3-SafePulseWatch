// Test harness assembled by run.py from actual firmware function bodies.
#include "policy.h"
#include "core.h"
#include "board.h"
#include "ui.h"
#include "settings.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include <time.h>
#include <setjmp.h>
#include <math.h>
#define ESP_LOGI(...)
#define ESP_LOGE(...)
#define ESP_LOGW(...)
#define portENTER_CRITICAL(...)
#define portEXIT_CRITICAL(...)
#define ble_gatts_chr_updated(...)
#define pdMS_TO_TICKS(x) (x)
enum { ESP_OK, ESP_ERR_NVS_NOT_FOUND, ESP_ERR_INVALID_SIZE, ESP_ERR_INVALID_RESPONSE };
typedef int esp_err_t, nvs_handle_t, QueueHandle_t, StaticQueue_t;
static int init_rc, read_rc, write_rc, commit_rc, writes;
static Store flash, published;
static int nvs_flash_init(void){return init_rc;}
static int nvs_open(const char *key,int mode,int *v){return 0;}
#define NVS_READWRITE 1
static int nvs_get_blob(int v,const char *k,Store *d,size_t *n){*d=flash;return read_rc;}
static void nvs_close(int v){}
static int nvs_set_blob(int v,const char *k,Store *d,size_t n){
  writes++; if (!write_rc) flash=*d; return write_rc;
}
static int nvs_commit(int v){return commit_rc;}
typedef struct {uint8_t ver;uint64_t id;uint8_t code;} Ack;
enum {acks=1,results,outbox};
static Ack ack;
static Event input;
static bool result_ready, result, secure, indications, phone_saved, transport_ready=true, network_ready=true;
static unsigned ms, cycles, sent;
static uint64_t alert_id;
static jmp_buf end;
static unsigned seconds(void){return ms/1000;}
static void publish_jobs(Store*d){published=*d;}
static int send_event(Event*e){sent++;return 0;}
static int xQueueReceive(int q,void *data,int delay){
  if(q==acks && ack.id){*(Ack*)data=ack;ack.id=0;return 1;}
  if(q==results && result_ready){*(bool*)data=result;result_ready=false;return 1;}
  if(!q && input.id){*(Event*)data=input; input.id=0;return 1;}
  return 0;
}
static int xQueueSend(int q,void*data,int delay){
  if(q==outbox)return 1;
  if(input.id)return 0;
  input=*(Event*)data;return 1;
}
static int uxQueueMessagesWaiting(int q){return !!input.id;}
static int uxQueueSpacesAvailable(int q){return 8-!!input.id;}
void queue_busy(bool b){}
static atomic_bool storage_error;
static Store db;
#define xTaskGetTickCount() ms
static void vTaskDelay(unsigned wait){
  ms+=wait;
  if(ms==100){assert(storage_error && db.count==1 && sent==1);write_rc=0;}
  if(!--cycles) longjmp(end,1);
}
/* TRANSPORT */
/* STORAGE */
enum { LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, GPIO_MODE_OUTPUT, LEDC_TIMER_0,
       LEDC_TIMER_10_BIT=10, LEDC_AUTO_CLK };
typedef struct {int speed_mode,timer_num,duty_resolution,freq_hz,clk_cfg;} ledc_timer_config_t;
typedef struct {int gpio_num,speed_mode,channel,timer_sel,duty;struct {int output_invert;}flags;} ledc_channel_config_t;
static int level[11], duty, edges;
static void gpio_set_level(int p,int on){level[p]=on;}
static void gpio_set_direction(int p,int mode){assert(level[10]==1);}
static int ledc_timer_config(ledc_timer_config_t*t){assert(t->freq_hz==2000 && t->duty_resolution==10);return 0;}
static int ledc_channel_config(ledc_channel_config_t*t){assert(t->gpio_num==10 && !t->duty && t->flags.output_invert);return 0;}
static int ledc_set_duty(int mode,int ch,int d){duty=d;edges++;return 0;}
static int ledc_update_duty(int mode,int ch){return 0;}
static void ledc_stop(int a,int b,int c){assert(0);}
/* PWM */
static bool ppg=true, fail_ptr, fail_data, overflow;
static int available;
static unsigned stream, sample_index, dr=32, di=32, changes;
bool optical_drive(unsigned r,unsigned i){
  assert(r>=32 && r<=56 && i>=32 && i<=56);
  dr=r;di=i;changes++;return true;
}
static void pack18(uint8_t *out, unsigned v) {
  out[0]=v>>16; out[1]=v>>8; out[2]=v;
}
static bool start_ppg(void){return true;}
static bool rd(int dev,int reg,uint8_t*b,int n){
  memset(b,0,n);
  if (stream) {
    if (reg==4) {
      // One sample every 10 ms, including when the CPU cannot poll.
      unsigned pending=ms/10+1-sample_index;
      assert(pending<32);
      b[0]=(sample_index+pending)&31;
      b[2]=sample_index&31;
      return true;
    }
    assert(reg==7 && n%6==0);
    for(int i=0;i<n;i+=6) {
      double wave=sin(2*3.14159265*1.25*sample_index/100);
      if(stream>=4){
        if(dr==32 || stream==5) wave=0;
        pack18(b+i,stream==6 && dr>32 ? 250000 : (62000+372*wave)*dr/32);
        pack18(b+i+3,(95000+950*wave)*di/32);
        ++sample_index;
        continue;
      }
      pack18(b+i,50000+300*wave);
      pack18(b+i+3,100000+1000*wave);
      ++sample_index;
    }
    return true;
  }
  if(reg==4){b[0]=available;b[1]=overflow;return !fail_ptr;}
  return !fail_data;
}
/* FIFO */
static View view;
static unsigned until;
static bool silence;
static int64_t esp_timer_get_time(void){return ms*1000LL;}
static void esp_fill_random(void*p,int n){memset(p,1,n);}
static int xTaskDelayUntil(int*wake,int dt){
  if(stream==2 && ms%2000==1000) dt=90;
  ms+=dt;if(ms>=until)longjmp(end,1);return 1;}
static void vTaskPrioritySet(void*a,int b){}
bool pressed(int pin){if(stream)return false;return pin==SOS ? ms>=100 && ms<3200 : silence && ms>=3500 && ms<3600;}
bool motion(float a[3]){return false;}
Settings get_settings(void){return DEFAULT_CONFIG;}
bool measure_now(void){return stream==3 && ms%1000==0;}
void sos_lock(bool b){}
bool pairing(void){return false;}
void setup_window(void){assert(0);}
void phone_test(void){assert(0);}
void track_alert(uint64_t id){alert_id=id;}
void link_status(View*v){}
static bool saw_full;
void screen_submit(const View*v){if(v->samples==800)saw_full=true;Frame f;view=*v;render(f,v);}
void publish_sample(uint8_t a,uint8_t b,uint8_t d,uint32_t e){}
static void run_loop(void){
  bool store_ready=true;
  int wake=0;
  /* LOOP */
static void scenario(unsigned limit,bool fn){
  c=(Core){.hr=255,.oxygen=255};ms=0;silence=fn;until=limit;
  storage_error=queue_full=true;input.id=0;edges=0;
  if(!setjmp(end))run_loop();
  assert(input.id && view.storage_error && view.queue_full);
}
static unsigned off_calls, on_calls, frames;
static bool write_oled(const uint8_t *bytes,size_t n){
  if(n==2 && bytes[1]==0xae) return ++off_calls>1;
  if(n==2 && bytes[1]==0xaf) ++on_calls;
  return true;
}
#include "ssd1306.h"
static void receive_frame(View *v){
  if(frames==5)longjmp(end,1);
  *v=(View){.page=HOME,.awake=frames==0 || frames==4};
  ++frames;
}
#define xQueueReceive(q,v,d) receive_frame(v)
#define vTaskDelay(ms) ((void)0)
/* OLED */
#undef xQueueReceive
#undef vTaskDelay
static bool replay(unsigned mode){
  saw_full=false; stream=mode; sample_index=ms=0; until=9500;
  c=(Core){.hr=255,.oxygen=255};
  if(!setjmp(end))run_loop();
  printf("replay %u samples=%u progress=%d BPM=%u SpO2=%u\n",
         mode,sample_index,c.n,c.hr,c.oxygen);
  return saw_full && c.hr==75 && c.oxygen==95;
}
int main(void){
  init_rc=9;assert(restore(&db)==9);
  init_rc=0;flash.count=17;assert(restore(&db)==ESP_ERR_INVALID_SIZE && !db.count && !writes);
  flash.count=1;assert(restore(&db)==ESP_ERR_INVALID_RESPONSE && !writes);
  read_rc=ESP_ERR_NVS_NOT_FOUND;assert(restore(&db)==0 && !db.count);
  secure=indications=writable=true;input=(Event){.ver=1,.kind=2,.id=7};write_rc=9;cycles=51;
  if(!setjmp(end))storage(NULL);
  assert(!storage_error && writes==2 && flash.count==1 && flash.jobs[0].e.id==7);
  commit_rc=8;assert(!save() && storage_error);commit_rc=0;assert(save() && !storage_error);
  puts("PASS NVS init, invalid blob, RAM delivery, write retry and commit recovery");
  result_ready=result=true;transport_tick(&db);assert(db.count==1 && db.jobs[0].state==1);
  db.jobs[1]=db.jobs[0];db.jobs[1].e.id=8;db.count=2;
  Store copy=db;rotate(&copy);assert(same_store(&copy,&db));
  assert(pending_ack(&db,8,1) && !pending_ack(&db,9,1) && !pending_ack(&db,8,2));
  ack=(Ack){1,8,1};transport_tick(&db);assert(db.count==1 && db.jobs[0].e.id==7);
  ack=(Ack){1,7,1};transport_tick(&db);assert(!db.count && !published.count);
  db.count=1;db.jobs[0]=(Job){.e={.id=9,.ver=1},.attempts=1};
  ack=(Ack){1,9,1};transport_tick(&db);assert(db.count && db.jobs[0].state==2);
  ack=(Ack){1,9,2};transport_tick(&db);assert(!db.count);
  puts("PASS HTTPS, late ACK, unknown ID, rotation, delegation and release");
  db.count=16;
  for(int i=0;i<16;i++)db.jobs[i]=(Job){.e={.id=100+i,.ver=1},.state=1};
  input=(Event){.id=200,.ver=1};
  cycles=1;if(!setjmp(end))storage(NULL);
  assert(queue_full && input.id==200 && db.count==16);
  ack=(Ack){1,105,1};cycles=1;if(!setjmp(end))storage(NULL);
  assert(!queue_full && db.count==15);
  cycles=1;if(!setjmp(end))storage(NULL);
  assert(!input.id && db.count==16 && db.jobs[15].e.id==200);
  puts("PASS full queue, release on late ACK and RAM backlog admission");
  Core x={.fall=true,.deadline=10000};
  assert(!buttons(&x,100,false,true) && x.fall);
  assert(!buttons(&x,140,false,true) && !x.fall);
  buzzer_init();alarm_set(true);assert(level[3] && duty==512);
  alarm_set(false);assert(!level[3] && duty==0);
  scenario(4000,false);assert(view.page==ALERT && view.awake);
  scenario(13200,false);assert(view.page==HOME && !duty && !level[3] && edges==40);
  scenario(4000,true);assert(view.page==HOME && !duty && !level[3]);
  scenario(30000,false);assert(view.page==HOME && !view.awake);
  puts("PASS PWM 20 pulses/10 s, FN countdown cancel, local silence, OLED returns and sleeps");
  Frame f; view.page=LINK;render(f,&view);view.queue_full=false;render(f,&view);
  view.ram_full=true;render(f,&view);view.page=ALERT;view.dropped=true;render(f,&view);
  if(!setjmp(end))worker(NULL);
  assert(off_calls==2 && on_calls==2);
  puts("PASS OLED sleep I2C failure, retry, wake and redraw");
  unsigned depth;
  uint32_t r[4],ir[4];fail_ptr=true;assert(optical(r,ir,&depth)==0);
  fail_ptr=false;available=2;assert(optical(r,ir,&depth)==2);
  fail_data=true;assert(optical(r,ir,&depth)<0);fail_data=false;overflow=true;assert(optical(r,ir,&depth)<0);
  Core y={0};
  for(int i=0;i<849;i++){
    double wave=sin(2*3.14159265*1.25*i/100);
    ppg_sample(&y,10*i,50000+300*wave,100000+1000*wave);
  }
  assert(y.hr==75 && y.oxygen==95);
  assert(view.battery==85);
  Core weak={.wear=2,.contact=50}, mismatch=weak;
  for(int i=0;i<800;i++){
    double w=sin(2*3.14159265*1.25*i/100);
    ppg_sample(&weak,10*i,88613+44*w,114371+88*w);
    ppg_sample(&mismatch,10*i,88613+44*sin(2*3.14159265*1.60*i/100),114371+88*w);
  }
  assert(weak.hr==75 && weak.oxygen==255 && weak.n==600);
  assert(mismatch.hr==255 && mismatch.oxygen==255);
  puts("PASS weak periodic signal HR only, discordant channels rejected");
  for(int j=3;j<=5;j++){
    Core drift={.wear=2,.contact=50}, baseline={.wear=2,.contact=50};
    for(int i=0;i<800;i++){
      double t=6.283185307*i/100;
      double w=sin(t*1.25), d=sin(t*.53);
      ppg_sample(&drift,10*i,88613+110*w+110*j*d,114371+225*w+120*j*d);
      ppg_sample(&baseline,10*i,88613+110*j*d,114371+120*j*d);
    }
    assert(drift.hr==75 && drift.oxygen==255);
    assert(baseline.hr==255 && baseline.oxygen==255);
  }
  puts("PASS 75 BPM under three slow drift levels, drift alone rejected");
  Core wrist={.wear=2,.contact=50};
  for(int i=0;i<800;i++){
    double a=2*3.14159265*1.25*i/100;
    double w=sin(a)*(1+.8*cos(a*.5));
    ppg_sample(&wrist,10*i,88613+464*w,114371+1000*w);
  }
  assert(wrist.repeat<=70 && wrist.hr==75 && wrist.oxygen==95);
  // Reject a borderline IR rhythm without red-channel corroboration.
  Core incoherent={.wear=2,.contact=50};
  Core noise={.wear=2,.contact=50};
  uint32_t seed=1;
  for(int i=0;i<800;i++){
    double a=2*3.14159265*1.25*i/100;
    double w=sin(a)*(1+.8*cos(a*.5));
    ppg_sample(&incoherent,10*i,88613,114371+1000*w);
    seed=seed*1664525u+1013904223u;
    ppg_sample(&noise,10*i,88613+(seed&2047),114371+(seed>>20));
  }
  assert(incoherent.hr==255 && incoherent.oxygen==255);
  assert(noise.hr==255 && noise.oxygen==255);
  puts("PASS uncorrelated noise and missing red pulsation rejected");
  Core edge={.wear=2,.contact=50};
  for(int i=0;i<30;i++) ppg_sample(&edge,i*10,5000,19500);
  assert(edge.n==30);
  ppg_sample(&edge,300,0,0);
  ppg_sample(&edge,310,0,0);
  assert(edge.n==30);
  ppg_sample(&edge,320,5000,21000);
  assert(edge.n==31);
  puts("PASS wrist modulation, threshold hysteresis, short dropouts and OLED battery");
  overflow=fail_data=false;
  bool normal=replay(1), stalled=replay(2), repeated=replay(3);
  fflush(stdout);
  assert(normal && stalled && repeated);
  for(int test=4;test<=6;test++){
    stream=test; sample_index=ms=changes=0; until=test==5?24500:20200;
    dr=di=32; c=(Core){.hr=255,.oxygen=255};
    if(!setjmp(end))run_loop();
    if(test==4) assert(dr==56 && di==50 && changes==1 && c.hr==75);
    else assert(changes==2 && dr==32 && di==32 && c.hr==255 && c.oxygen==255);
  }
  puts("PASS adaptive exposure, separate channels, flat and clipping fallback");
  // Verify that genuine gaps, contact loss and a flat signal are rejected.
  Core z={.wear=2,.contact=50,.n=555,.lastPPG=1000,.hr=75,.oxygen=95};
  ppg_sample(&z,1090,50000,100000);
  assert(z.n==1);
  for(unsigned i=1;i<=3;i++)ppg_sample(&z,1090+10*i,0,0);
  assert(!z.n && z.hr==255 && z.oxygen==255);
  for(unsigned i=1;i<=800;i++)ppg_sample(&z,1120+10*i,50000,100000);
  assert(z.quality && z.hr==255 && z.oxygen==255);
  assert(z.n==600);
  for(int i=1;i<=800;i++){
    double w=sin(2*3.14159265*1.25*i/100);
    ppg_sample(&z,z.lastPPG+10,88613+464*w,114371+1000*w);
  }
  assert(z.hr==75 && z.oxygen==95);
  buttons(&z,z.lastPPG+501,false,false);
  assert(!z.wear && !z.quality && !z.n);
  puts("PASS actual gaps, contact loss, flat signal and sensor timeout");
  puts("PASS FIFO backlog and repeated BLE measurement requests");
  puts("PASS OLED error frames, FIFO pointer/data faults, overflow and synthetic 75 BPM / 95%");
}
