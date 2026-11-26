#include <assert.h>
#include <setjmp.h>
#include "feedback_internal.h"
#include "bsp/speaker_playback.h"
#include "slashvibe_sound_assets.h"
#include "slashvibe_builtin_sounds.h"

static void (*worker)(void *);
static jmp_buf idle;
static bool out_active, ota, busy, owned;
static unsigned session = 1, completed;
static size_t frames_written, clip_offset;
static bool start_usb_output_after_write;
static sv_feedback_suppression_t suppression(void) {
    return (sv_feedback_suppression_t){.usb_audio_streaming=true, .ota_active=ota};
}
static bool allowed(uint32_t gen,uint32_t binding) { return gen==session && binding==1 && !out_active && !ota; }
void *xTaskCreateStatic(void (*fn)(void *),const char *n,unsigned b,void *ctx,int pr,StackType_t *s,StaticTask_t *t) {
    worker=fn; return t;
}
unsigned ulTaskNotifyTake(int clear,unsigned timeout) { longjmp(idle,1); }
static void drain(void) { if(!setjmp(idle)) worker(NULL); }
atomic_bool sv_sound_effects_enabled=true, sv_sound_startup_enabled=true;
_Atomic(board_audio_diag_startup_preset_t) sv_sound_startup_preset;
size_t board_audio_diag_startup_preset_count(void) { return 3; }
esp_err_t sv_speaker_init(void) { return ESP_OK; }
esp_err_t sv_speaker_begin(const sv_speaker_format_t *f,uint32_t ms,sv_speaker_session_t *id) {
    if(busy) return ESP_ERR_INVALID_STATE;
    assert(!owned && f->rate_hz==32000); owned=true; clip_offset=0; *id=9; return ESP_OK;
}
esp_err_t sv_speaker_end(sv_speaker_session_t id,uint32_t ms) { assert(owned && id==9); owned=false; completed++; return ESP_OK; }
esp_err_t sv_speaker_abort(sv_speaker_session_t id) { assert(owned); owned=false; return ESP_OK; }
esp_err_t sv_speaker_status(sv_speaker_status_t *s) { return ESP_FAIL; }
esp_err_t sv_speaker_write(sv_speaker_session_t id,const int16_t *pcm,size_t n,uint32_t ms,size_t *written) {
    assert(owned && id==9);
    size_t total;
    const int16_t *clip = sv_builtin_sound_samples(SV_FEEDBACK_VOICE_START, &total);
    for(size_t i=0; i<n; ++i) {
        int16_t expected = clip_offset < total ? clip[clip_offset] : 0;
        assert(pcm[2*i] == expected && pcm[2*i+1] == expected);
        ++clip_offset;
    }
    if(start_usb_output_after_write) out_active=true;
    frames_written+=n; *written=n; return ESP_OK;
}
bool sv_sound_asset_transfer_active(void) { return false; }
bool sv_sound_asset_info(sv_sound_asset_slot_t s,size_t *n) { return false; }
esp_err_t sv_sound_asset_read(sv_sound_asset_slot_t s,size_t offset,void *out,size_t n) { return ESP_FAIL; }
void board_audio_diag_play_locked(board_audio_diag_code_t code) { assert(false); }

int main(void) {
    sv_sound_feedback_platform_t platform={.suppression=suppression,.recording_allowed=allowed};
    assert(sv_sound_feedback_set_platform(&platform)==ESP_OK && board_audio_diag_init_async()==ESP_OK);
    assert(sv_sound_feedback_request(SV_FEEDBACK_READY)==SV_SOUND_FEEDBACK_SUPPRESSED);
    for(unsigned r=1;r<=2;++r) {
        assert(sv_sound_feedback_recording_transition(1,1,r,true)==SV_SOUND_FEEDBACK_QUEUED);
        assert(sv_sound_feedback_recording_transition(1,1,r,false)==SV_SOUND_FEEDBACK_QUEUED);
    }
    assert(sv_sound_feedback_recording_transition(1,1,3,true)==SV_SOUND_FEEDBACK_BUSY);
    assert(frames_written==0); drain();
    size_t samples; assert(sv_builtin_sound_samples(SV_FEEDBACK_VOICE_START,&samples));
    assert(completed==4 && frames_written==4*(samples+AUDIO_DIAG_CHUNK_FRAMES));
    assert(sv_sound_feedback_recording_transition(1,1,3,true)==SV_SOUND_FEEDBACK_QUEUED);
    session++; drain(); assert(completed==4);
    out_active=true; assert(sv_sound_feedback_recording_transition(2,1,4,true)==SV_SOUND_FEEDBACK_SUPPRESSED);
    out_active=false; ota=true; assert(sv_sound_feedback_recording_transition(2,1,4,false)==SV_SOUND_FEEDBACK_SUPPRESSED);
    ota=false; busy=true; assert(sv_sound_feedback_recording_transition(2,1,5,true)==SV_SOUND_FEEDBACK_QUEUED);
    drain(); assert(completed==4 && !owned);
    busy=false; start_usb_output_after_write=true;
    size_t before = frames_written;
    assert(sv_sound_feedback_recording_transition(2,1,6,true)==SV_SOUND_FEEDBACK_QUEUED);
    drain(); assert(frames_written==before+AUDIO_DIAG_CHUNK_FRAMES && !owned && completed==4);
    out_active=false;
    sv_sound_effects_enabled=false;
    assert(sv_sound_feedback_recording_transition(2,1,5,false)==SV_SOUND_FEEDBACK_SUPPRESSED);
}
