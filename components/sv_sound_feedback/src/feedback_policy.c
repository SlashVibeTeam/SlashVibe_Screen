#include "feedback_internal.h"
#include <stddef.h>

uint8_t sv_feedback_cue_priority(sv_feedback_cue_t cue)
{
    switch(cue) {
    case SV_FEEDBACK_ERROR: return 3;
    case SV_FEEDBACK_ATTENTION:
    case SV_FEEDBACK_TASK_STATE_CHANGE:
    case SV_FEEDBACK_VOICE_START:
    case SV_FEEDBACK_VOICE_STOP:
    case SV_FEEDBACK_READY: return 2;
    case SV_FEEDBACK_CONFIRM:
    case SV_FEEDBACK_CANCEL: return 1;
    default: return 0;
    }
}

bool sv_feedback_suppression_is_active(const sv_feedback_suppression_t *suppression)
{
    if(suppression == NULL) return false;
    return suppression->ptt_active || suppression->usb_audio_streaming || suppression->ota_active;
}

uint8_t audio_feedback_priority(board_audio_diag_code_t code)
{
    switch(code) {
    case BOARD_AUDIO_DIAG_ERROR:
        return 3;
    case BOARD_AUDIO_DIAG_USB_READY:
        return 2;
    case BOARD_AUDIO_DIAG_PATTERN_SUBMITTED:
        return 1;
    case BOARD_AUDIO_DIAG_BOOT:
    case BOARD_AUDIO_DIAG_LCD_BEGIN:
    case BOARD_AUDIO_DIAG_LCD_RETURNED:
    default:
        return 0;
    }
}

board_audio_diag_code_t audio_feedback_item_code(const sv_audio_feedback_item_t *item)
{
    if(item == NULL || item->kind == SV_AUDIO_FEEDBACK_ITEM_DIAGNOSTIC) {
        return item == NULL ? BOARD_AUDIO_DIAG_ERROR : (board_audio_diag_code_t)item->identity;
    }
    switch((sv_feedback_cue_t)item->identity) {
    case SV_FEEDBACK_ERROR:
        return BOARD_AUDIO_DIAG_ERROR;
    case SV_FEEDBACK_ATTENTION:
    case SV_FEEDBACK_READY:
        return BOARD_AUDIO_DIAG_USB_READY;
    case SV_FEEDBACK_CONFIRM:
        return BOARD_AUDIO_DIAG_PATTERN_SUBMITTED;
    case SV_FEEDBACK_ENTER:
    case SV_FEEDBACK_BACK:
    case SV_FEEDBACK_CANCEL:
    case SV_FEEDBACK_BOUNDARY:
    case SV_FEEDBACK_NAVIGATE:
    default:
        return BOARD_AUDIO_DIAG_LCD_BEGIN;
    }
}
