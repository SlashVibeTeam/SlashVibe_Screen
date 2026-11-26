#include "sv_smoke_runner.h"
#include "sdkconfig.h"
#if CONFIG_DEBUG_LOG_ENABLE
#include "esp_log.h"
#endif
#include "checks.h"
#include "deadline.h"
#include "bsp/usb_device.h"
#include "bsp/display_native.h"
#include "bsp/mic_tx_usb.h"
#include "bsp/speaker.h"
#include "usb_cdc_runtime.h"
#include "sv_debug_usb.h"
#include "usb_ota_session_runtime.h"
#include "slashvibe_tx_usb_ota_bridge.h"
#include "slashvibe_mic_ota_channel.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "slashvibe_hall_command.h"
#include "display_lifecycle.h"
#include "sv_mic/sv_mic_diagnostics.h"
#include "sv_input.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct { const char *name; uint32_t budget_ms; esp_err_t (*check)(int64_t, sv_smoke_result_t *); } smoke_case_t;
static const smoke_case_t cases[] = {
    {"display",10000,sv_smoke_display_check}, {"rx",8000,sv_smoke_rx_check},
    {"pcm",10000,sv_smoke_pcm_check}, {"input",6000,sv_smoke_input_check},
    {"speaker",4000,sv_smoke_speaker_check}, {"pogo",15000,sv_smoke_pogo_check},
};
typedef struct {
    uint32_t id, mask, generation, budget_ms;
    int64_t started, cases_end, report_end;
} smoke_job_t;
static smoke_job_t job;
static atomic_bool busy, queued;
static bool awaiting_cleanup; /* Only accessible to the test worker. */
static TaskHandle_t task;
static StaticTask_t task_storage;
static StackType_t task_stack[6144 / sizeof(StackType_t)];

bool sv_smoke_busy(void) { return atomic_load_explicit(&busy, memory_order_acquire); }

static bool maintenance_active(void)
{
    slashvibe_ac710_pair_runtime_status_t pair;
    slashvibe_ac710_pair_runtime_get_status(&pair);
    return usb_ota_session_runtime_is_active() || slashvibe_mic_ota_active() ||
        slashvibe_tx_usb_ota_bridge_is_active() || slashvibe_hall_command_active() || pair.active;
}

static bool connected(uint32_t generation)
{
    bsp_usb_device_status_t status;
    bsp_usb_device_get_status(&status);
    return status.cdc_connected && !status.suspended &&
        generation == usb_cdc_runtime_connection_generation();
}

static esp_err_t transport_error(esp_err_t result)
{
#if CONFIG_DEBUG_LOG_ENABLE
    ESP_LOGW("v6_smoke", "reply unavailable: %s", esp_err_to_name(result));
#endif
    return result;
}

static esp_err_t send_line(uint32_t generation, int64_t deadline, const char *line)
{
    if(strlen(line) > 638) return transport_error(ESP_ERR_INVALID_SIZE);
    int64_t limit = esp_timer_get_time() + 100000;
    if(limit > deadline) limit = deadline;
    while(esp_timer_get_time() < limit) {
        esp_err_t result = sv_debug_usb_reply_bound(line,generation,0);
        if(result != ESP_ERR_NOT_FINISHED) return result==ESP_OK ? ESP_OK : transport_error(result);
        vTaskDelay(1);
    }
    return transport_error(ESP_ERR_TIMEOUT);
}

static esp_err_t availability(unsigned index)
{
    switch(index) {
    case 0: return display_lifecycle_phase()==DISPLAY_LIFECYCLE_PHASE_NORMAL &&
        !display_lifecycle_animation_paused() && bsp_display_brightness_get()>0 ? ESP_OK : ESP_ERR_INVALID_STATE;
    case 1: { sv_mic_rx_uart_stats_t stats;return sv_mic_rx_uart_stats(&stats); }
    case 2: { sv_mic_capture_stats_t stats;return sv_mic_capture_stats(&stats); }
    case 3: { slashvibe_action_input_port_snapshot_t input;slashvibe_action_input_port_snapshot(&input);
        return input.ui_ready ? ESP_OK : ESP_ERR_INVALID_STATE; }
    case 4: { sv_speaker_status_t speaker;esp_err_t result=sv_speaker_status(&speaker);
        return result!=ESP_OK ? result : speaker.ready ? ESP_OK : ESP_ERR_INVALID_STATE; }
    case 5: { slashvibe_tx_usb_runtime_status_t tx;slashvibe_tx_usb_runtime_get_status(&tx);
        if(!tx.feature_enabled) return ESP_ERR_NOT_SUPPORTED;
        return tx.session.protocol_ready && tx.session.enumerated ? ESP_OK : ESP_ERR_INVALID_STATE; }
    }
    return ESP_ERR_NOT_SUPPORTED;
}

static const char *case_status(esp_err_t result, bool preflight)
{
    if(result==ESP_OK) return "PASS";
    if(result==ESP_ERR_NOT_SUPPORTED) return "UNSUPPORTED";
    if(result==ESP_ERR_NOT_FINISHED) return "BUSY";
    if(preflight && result==ESP_ERR_INVALID_STATE) return "BLOCKED_V6";
    return result==ESP_ERR_TIMEOUT ? "TIMEOUT" : "FAIL";
}

static esp_err_t report_case(const smoke_job_t *run, unsigned index, const char *status,
                              esp_err_t result, const sv_smoke_result_t *value)
{
    char line[620];
    int length=snprintf(line,sizeof(line),
        "SVDBG:SMOKE {\"id\":%" PRIu32 ",\"event\":\"case\",\"case\":\"%s\",\"status\":\"%s\",\"code\":%d,"
        "\"count\":%" PRIu32 ",\"expected\":%" PRIu32 ",\"epoch\":%" PRIu32 ",\"probe_id\":%" PRIu32 ","
        "\"first\":%" PRIu32 ",\"last\":%" PRIu32 ",\"fence\":%" PRIu64 ",\"submission\":%" PRIu64 ","
        "\"level\":%.6f,\"cleanup\":%d}",run->id,cases[index].name,status,(int)result,
        value->count,value->expected_count,value->epoch,value->request_id,value->first_sequence,
        value->last_sequence,value->display_fence,value->display_submission,
        isfinite(value->level)?(double)value->level:0.0,(int)value->cleanup_error);
    if(length<0 || (size_t)length>=sizeof(line)) return ESP_ERR_INVALID_SIZE;
    return send_line(run->generation,run->report_end,line);
}

static bool clean_resources(void)
{
    esp_err_t audio = sv_smoke_audio_cleanup();
    return audio==ESP_OK && !sv_smoke_display_pending();
}

static void execute(const smoke_job_t *run)
{
    bool pass=true, delivery=true, stop=false;
    for(unsigned i=0;i<6;i++) {
        if(!connected(run->generation)) { (void)transport_error(ESP_ERR_INVALID_STATE);delivery=false;break; }
        sv_smoke_result_t result={0};
        esp_err_t code=ESP_OK;
        const char *status="NOT_SELECTED";
        if(run->mask & (1u<<i)) {
            if(maintenance_active()) stop=true;
            if(stop || esp_timer_get_time()>=run->cases_end) {
                status="NOT_RUN";code=ESP_ERR_INVALID_STATE;
            } else {
                code=availability(i);
                bool preflight=code!=ESP_OK;
                if(code==ESP_OK) {
                    int64_t deadline=esp_timer_get_time()+(int64_t)cases[i].budget_ms*1000;
                    if(deadline>run->cases_end) deadline=run->cases_end;
                    code=cases[i].check(deadline,&result);
                    if(code==ESP_OK && result.cleanup_error!=ESP_OK) code=result.cleanup_error;
                }
                status=case_status(code,preflight);
            }
            if(strcmp(status,"PASS")!=0) pass=false;
        }
        if(report_case(run,i,status,code,&result)!=ESP_OK) { delivery=false;break; }
    }
    awaiting_cleanup=!clean_resources();
    if(delivery && connected(run->generation)) {
        char line[192];
        snprintf(line,sizeof(line),"SVDBG:SMOKE {\"id\":%" PRIu32 ",\"event\":\"done\",\"pass\":%s,"
            "\"cleanup_pending\":%s,\"elapsed_ms\":%" PRIi64 "}",run->id,
            pass&&!awaiting_cleanup?"true":"false",awaiting_cleanup?"true":"false",
            (esp_timer_get_time()-run->started)/1000);
        (void)send_line(run->generation,run->report_end,line);
    }
    if(!awaiting_cleanup) atomic_store_explicit(&busy,false,memory_order_release);
}

static void worker(void *unused)
{
    (void)unused;
    for(;;) {
        (void)ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1000));
        if(atomic_exchange_explicit(&queued,false,memory_order_acquire)) {
            smoke_job_t run=job;
            execute(&run);
        } else if(awaiting_cleanup && clean_resources()) {
            awaiting_cleanup=false;
            atomic_store_explicit(&busy,false,memory_order_release);
        }
    }
}

static bool space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
static const char *skip_space(const char *p) { while(space(*p)) ++p;return p; }
static bool parse_id(const char **input,uint32_t *id)
{
    const char *p=skip_space(*input);
    if(*p<'0' || *p>'9') return false;
    uint32_t value=0;
    while(*p>='0' && *p<='9') {
        unsigned digit=(unsigned)(*p++-'0');
        if(value>(UINT32_MAX-digit)/10) return false;
        value=value*10+digit;
    }
    if(!value || !space(*p)) return false;
    *id=value;*input=skip_space(p);return true;
}
static uint32_t selection(const char *p)
{
    char name[16];size_t length=0;
    while(p[length] && !space(p[length])) ++length;
    if(!length || length>=sizeof(name) || *skip_space(p+length)) return 0;
    memcpy(name,p,length);name[length]=0;
    if(strcmp(name,"all")==0) return 31;
    if(strcmp(name,"all_pogo")==0) return 63;
    for(unsigned i=0;i<6;i++) if(strcmp(name,cases[i].name)==0) return 1u<<i;
    return 0;
}
static void reject(uint32_t id,uint32_t generation,esp_err_t code)
{
    char line[128];
    snprintf(line,sizeof(line),"SVDBG:SMOKE {\"id\":%" PRIu32 ",\"event\":\"rejected\",\"code\":%d}",id,(int)code);
    (void)send_line(generation,esp_timer_get_time()+100000,line);
}

bool sv_smoke_process_command(const char *line)
{
    const char *p=line;
    if(strncmp(p,"SVDBG:",6)==0) p+=6;
    if(strncmp(p,"SMOKE",5)!=0 || (p[5] && !space(p[5]))) return false;
    int64_t started=esp_timer_get_time();
    p+=5;uint32_t id=0;
    uint32_t generation=usb_cdc_runtime_connection_generation();
    if(!parse_id(&p,&id)) { reject(id,generation,ESP_ERR_INVALID_ARG);return true; }
    uint32_t mask=selection(p);
    if(!mask) { reject(id,generation,ESP_ERR_INVALID_ARG);return true; }
    bool expected=false;
    if(!atomic_compare_exchange_strong_explicit(&busy,&expected,true,memory_order_acq_rel,memory_order_acquire)) {
        reject(id,generation,ESP_ERR_NOT_FINISHED);return true;
    }
    if(maintenance_active()) {
        atomic_store_explicit(&busy,false,memory_order_release);
        reject(id,generation,ESP_ERR_NOT_FINISHED);return true;
    }
    uint32_t checks_ms=0;
    for(unsigned i=0;i<6;i++) if(mask&(1u<<i)) checks_ms+=cases[i].budget_ms;
    job=(smoke_job_t){.id=id,.mask=mask,.generation=generation,.budget_ms=checks_ms+7000,
        .started=started,.cases_end=started+(int64_t)(checks_ms+1000)*1000,
        .report_end=started+(int64_t)(checks_ms+2000)*1000};
    if(!task) task=xTaskCreateStatic(worker,"v6_smoke",6144,NULL,4,task_stack,&task_storage);
    if(!task) {
        atomic_store_explicit(&busy,false,memory_order_release);
        reject(id,generation,ESP_ERR_NO_MEM);return true;
    }
    char accepted[160];
    snprintf(accepted,sizeof(accepted),"SVDBG:SMOKE {\"id\":%" PRIu32 ",\"event\":\"accepted\",\"mask\":%" PRIu32 ",\"budget_ms\":%" PRIu32 "}",id,mask,job.budget_ms);
    if(send_line(generation,started+100000,accepted)!=ESP_OK) {
        atomic_store_explicit(&busy,false,memory_order_release);return true;
    }
    atomic_store_explicit(&queued,true,memory_order_release);
    xTaskNotifyGive(task);
    return true;
}
