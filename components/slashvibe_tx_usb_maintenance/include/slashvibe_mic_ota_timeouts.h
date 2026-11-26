#pragma once

#include <stdint.h>

/* Shared TX USB / RX UART request budgets, measured from admission.
 * The bridge must cover queueing + a complete write + the target reply.
 * creator_tools/device/mic_ota_timeouts.py mirrors this contract for PC senders. */
#define SV_MIC_OTA_QUEUE_TIMEOUT_MS 2000u
#define SV_MIC_OTA_WRITE_TIMEOUT_MS 3000u
#define SV_MIC_OTA_REPLY_TIMEOUT_MS 2000u
#define SV_MIC_OTA_REQUEST_TIMEOUT_MS 7000u
#define SV_MIC_OTA_BEGIN_TIMEOUT_MS 8000u
#define SV_MIC_OTA_END_TIMEOUT_MS 9000u
#define SV_MIC_OTA_HOST_MARGIN_MS 2000u

_Static_assert(SV_MIC_OTA_REQUEST_TIMEOUT_MS >= SV_MIC_OTA_QUEUE_TIMEOUT_MS +
    SV_MIC_OTA_WRITE_TIMEOUT_MS + SV_MIC_OTA_REPLY_TIMEOUT_MS,
    "OTA bridge deadline must cover queue, write and reply");
_Static_assert(SV_MIC_OTA_BEGIN_TIMEOUT_MS >= SV_MIC_OTA_REQUEST_TIMEOUT_MS &&
    SV_MIC_OTA_END_TIMEOUT_MS >= SV_MIC_OTA_REQUEST_TIMEOUT_MS,
    "OTA stage deadlines must cover the ordinary request budget");

/* TX and RX wire opcodes: BEGIN=1, DATA=2, END=3, ABORT=4, QUERY=5. */
static inline uint64_t slashvibe_mic_ota_request_timeout_us(uint8_t op)
{
    const uint32_t ms = op == 1u ? SV_MIC_OTA_BEGIN_TIMEOUT_MS :
                        op == 3u ? SV_MIC_OTA_END_TIMEOUT_MS :
                                   SV_MIC_OTA_REQUEST_TIMEOUT_MS;
    return (uint64_t)ms * 1000u;
}
