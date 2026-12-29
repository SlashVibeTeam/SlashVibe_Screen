#include "slashvibe_tx_usb_command.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "bsp/mic_tx_usb.h"
#include "slashvibe_ac710_pair_runtime.h"
#include "sdkconfig.h"
#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
#include "usb/cdc_acm_host.h"
#endif

static void emit(const slashvibe_debug_command_io_t *io,
                 void *context,
                 const char *line)
{
    if (io != NULL && io->emit != NULL) io->emit(line, context);
}

static const char *state_name(slashvibe_tx_usb_state_t state)
{
    switch (state) {
    case SLASHVIBE_TX_USB_STATE_DISABLED: return "DISABLED";
    case SLASHVIBE_TX_USB_STATE_WAIT_POWER: return "WAIT_POWER";
    case SLASHVIBE_TX_USB_STATE_WAIT_DEVICE: return "WAIT_DEVICE";
    case SLASHVIBE_TX_USB_STATE_HANDSHAKE: return "HANDSHAKE";
    case SLASHVIBE_TX_USB_STATE_READY: return "READY";
    case SLASHVIBE_TX_USB_STATE_POWER_FAULT: return "POWER_FAULT";
    case SLASHVIBE_TX_USB_STATE_STOPPED: return "STOPPED";
    default: return "NA";
    }
}

static const char *speed_name(uint8_t speed)
{
    switch (speed) {
    case 0u: return "LS";
    case 1u: return "FS";
    case 2u: return "HS";
    default: return "UNKNOWN";
    }
}

static const char *pair_state_name(slashvibe_ac710_pair_runtime_state_t state)
{
    switch (state) {
    case SLASHVIBE_AC710_PAIR_RUNTIME_DISABLED: return "DISABLED";
    case SLASHVIBE_AC710_PAIR_RUNTIME_IDLE: return "IDLE";
    case SLASHVIBE_AC710_PAIR_RUNTIME_WAIT_USB: return "WAIT_USB";
    case SLASHVIBE_AC710_PAIR_RUNTIME_RUNNING: return "RUNNING";
    case SLASHVIBE_AC710_PAIR_RUNTIME_COMPLETE: return "COMPLETE";
    case SLASHVIBE_AC710_PAIR_RUNTIME_ERROR: return "ERROR";
    default: return "NA";
    }
}

static const char *pair_failure_name(slashvibe_ac710_pair_failure_t failure)
{
    switch (failure) {
    case SLASHVIBE_AC710_PAIR_FAILURE_NONE: return "NONE";
    case SLASHVIBE_AC710_PAIR_FAILURE_START: return "START";
    case SLASHVIBE_AC710_PAIR_FAILURE_TIMEOUT: return "TIMEOUT";
    case SLASHVIBE_AC710_PAIR_FAILURE_TRANSPORT: return "TRANSPORT";
    case SLASHVIBE_AC710_PAIR_FAILURE_QUEUE: return "QUEUE_OVERFLOW";
    case SLASHVIBE_AC710_PAIR_FAILURE_SCREEN_OTA: return "SCREEN_OTA";
    case SLASHVIBE_AC710_PAIR_FAILURE_PEER: return "PEER";
    default: return "NA";
    }
}

static const char *test_result(
    const slashvibe_tx_usb_runtime_status_t *status)
{
    if (!status->feature_enabled) return "DISABLED";
    if (!status->hardware_confirmed) return "BLOCKED_HW";
    if (!status->runtime_started || !status->host_installed ||
        !status->cdc_driver_installed) return "FAIL_HOST";
    if (status->session.state == SLASHVIBE_TX_USB_STATE_POWER_FAULT) {
        return "FAIL_POWER";
    }
    if (!status->session.power_ready) return "WAIT_POWER";
    if (status->session.protocol_ready) return "PASS_PROTOCOL";
    if (status->session.enumerated) return "PASS_CDC";
    if (status->usb_device_present) return "PASS_ENUM";
    if (status->usb_device_ever_seen) return "PASS_ENUM_DETACHED";
    return "WAIT_DEVICE";
}

static void emit_send_failure(const slashvibe_debug_command_io_t *io, void *context,
                              const char *label,
                              const slashvibe_tx_usb_send_failure_t *f)
{
    if (!f->valid) return;
    char line[320];
    snprintf(line, sizeof(line),
        "SVDBG:TXUSB TX_FAIL %s ms=%" PRIu32 " stage=%u result=0x%x name=%s request=%" PRIu32 " wire=%u op=%u offset=%" PRIu32 " bytes=%" PRIu32 " elapsed_us=%" PRIu32 " budget_ms=%" PRIu32,
        label, f->at_ms, f->stage, (unsigned)f->result, esp_err_to_name(f->result),
        f->request_id, f->wire_sequence, f->op, f->offset, f->wire_length,
        f->elapsed_us, f->budget_ms);
    emit(io, context, line);
}

static const char *diag_kind_name(uint32_t kind)
{
    switch (kind) {
    case SLASHVIBE_TX_USB_DIAG_PREPARE: return "PREPARE";
    case SLASHVIBE_TX_USB_DIAG_ACTIVATE: return "ACTIVATE";
    case SLASHVIBE_TX_USB_DIAG_DEVICE_SEEN: return "DEVICE_SEEN";
    case SLASHVIBE_TX_USB_DIAG_HOST_COUNT: return "HOST_COUNT";
    case SLASHVIBE_TX_USB_DIAG_OPEN: return "OPEN";
    case SLASHVIBE_TX_USB_DIAG_DTR: return "DTR";
    case SLASHVIBE_TX_USB_DIAG_CDC_DISCONNECT: return "CDC_DISCONNECT";
    case SLASHVIBE_TX_USB_DIAG_CDC_ERROR: return "CDC_ERROR";
    case SLASHVIBE_TX_USB_DIAG_HOST_ERROR: return "HOST_ERROR";
    case SLASHVIBE_TX_USB_DIAG_NO_CLIENTS: return "NO_CLIENTS";
    case SLASHVIBE_TX_USB_DIAG_ALL_FREE: return "ALL_FREE";
    default: return "UNKNOWN";
    }
}

static void emit_diag_event(const slashvibe_debug_command_io_t *io, void *context,
                            const char *label,
                            const slashvibe_tx_usb_diag_event_t *event)
{
    char line[256];
    snprintf(line, sizeof(line),
             "SVDBG:TXUSB DIAG %s seq=%" PRIu32 " ms=%" PRIu32 " kind=%s result=0x%x detail=0x%" PRIx32 " free=%" PRIu32 " largest=%" PRIu32,
             label, event->sequence, event->at_ms, diag_kind_name(event->kind),
             (unsigned int)event->result, event->detail,
             event->internal_free, event->internal_largest);
    emit(io, context, line);
    if (event->kind == SLASHVIBE_TX_USB_DIAG_OPEN) {
        snprintf(line, sizeof(line),
                 "SVDBG:TXUSB DIAG %s_open seq=%" PRIu32 " attempt=%" PRIu32 " stage=%s elapsed_ms=%" PRIu32 " devices=%" PRIu32 " addr=%" PRIu32 " config_len=%" PRIu32 " native_result=0x%" PRIx32,
                 label, event->sequence, event->attempt,
                 slashvibe_tx_usb_runtime_open_stage_name(event->stage),
                 event->elapsed_ms, event->device_count, event->matched_address,
                 event->config_length, event->detail);
        emit(io, context, line);
    }
}

static void emit_diag_descriptors(const slashvibe_debug_command_io_t *io, void *context)
{
    slashvibe_tx_usb_diag_descriptor_t descriptor;
    slashvibe_tx_usb_runtime_get_descriptor(&descriptor);
    char line[224];
    snprintf(line, sizeof(line),
             "SVDBG:TXUSB DIAG descriptor gen=%" PRIu32 " ms=%" PRIu32 " addr=%" PRIu32 " device=%" PRIu32 "/%" PRIu32 " config=%" PRIu32 "/%" PRIu32 " truncated=%d device_result=0x%x config_result=0x%x",
             descriptor.generation, descriptor.at_ms, descriptor.address,
             descriptor.device_stored, descriptor.device_length,
             descriptor.config_stored, descriptor.config_length,
             descriptor.config_stored < descriptor.config_length,
             (unsigned int)descriptor.device_result, (unsigned int)descriptor.config_result);
    emit(io, context, line);
    for (unsigned kind = 0u; kind < 2u; ++kind) {
        const size_t length = kind ? descriptor.config_stored : descriptor.device_stored;
        for (size_t offset = 0u; offset < length;) {
            uint8_t bytes[SLASHVIBE_TX_USB_DIAG_READ_BYTES];
            const size_t count = slashvibe_tx_usb_runtime_read_descriptor(
                descriptor.generation, kind != 0u, offset, bytes, sizeof(bytes));
            if (count == 0u) {
                emit(io, context, "SVDBG:TXUSB DIAG descriptor_changed=1 retry_DIAG=1");
                return;
            }
            int used = snprintf(line, sizeof(line),
                                "SVDBG:TXUSB DIAG %s offset=%u hex=",
                                kind ? "config" : "device", (unsigned int)offset);
            for (size_t i = 0u; i < count && used > 0 && (size_t)used + 2u < sizeof(line); ++i)
                used += snprintf(line + used, sizeof(line) - (size_t)used, "%02x", bytes[i]);
            emit(io, context, line);
            offset += count;
        }
    }
}

static void emit_native_events(const slashvibe_debug_command_io_t *io, void *context)
{
#if CONFIG_SLASHVIBE_TX_USB_MAINTENANCE_ENABLE
    cdc_acm_host_event_diagnostics_t native = {0};
    const esp_err_t result = cdc_acm_host_get_event_diagnostics(&native);
    char line[224];
    snprintf(line, sizeof(line),
             "SVDBG:TXUSB DIAG native_new count=%" PRIu32 " addr=%" PRIu32 " ms=%" PRIu32 " open=0x%x close=0x%x snapshot=0x%x",
             native.new_dev_count, native.new_dev_address, native.new_dev_ms,
             (unsigned int)native.new_dev_open_result,
             (unsigned int)native.new_dev_close_result, (unsigned int)result);
    emit(io, context, line);
    snprintf(line, sizeof(line),
             "SVDBG:TXUSB DIAG native_gone count=%" PRIu32 " ms=%" PRIu32 " resume_count=%" PRIu32 " resume_ms=%" PRIu32 " resume_result=0x%x",
             native.gone_count, native.gone_ms, native.resume_count, native.resume_ms,
             (unsigned int)native.resume_result);
    emit(io, context, line);
#else
    emit(io, context, "SVDBG:TXUSB DIAG native=DISABLED");
#endif
}

static void emit_diagnostics(const slashvibe_debug_command_io_t *io, void *context)
{
    slashvibe_tx_usb_diag_summary_t summary;
    slashvibe_tx_usb_runtime_get_diag(&summary);
    char line[224];
    snprintf(line, sizeof(line),
             "SVDBG:TXUSB DIAG free=%" PRIu32 " largest=%" PRIu32 " open_failures=%" PRIu32 " no_mem=%" PRIu32 " first=%d first_no_mem=%d host_errors=%" PRIu32 " no_clients=%" PRIu32,
             summary.internal_free, summary.internal_largest, summary.open_failures,
             summary.open_no_mem, summary.first_open_valid, summary.first_no_mem_valid,
             summary.host_errors, summary.no_clients);
    emit(io, context, line);
    for (unsigned i = 0u; i < SLASHVIBE_TX_USB_DIAG_ERROR_TYPES; ++i) {
        if (summary.errors[i].count == 0u) continue;
        snprintf(line, sizeof(line), "SVDBG:TXUSB DIAG open_error result=0x%x count=%" PRIu32,
                 (unsigned int)summary.errors[i].result, summary.errors[i].count);
        emit(io, context, line);
    }
    snprintf(line, sizeof(line),
             "SVDBG:TXUSB DIAG ring first=%" PRIu32 " next=%" PRIu32 " overwritten=%" PRIu32 " error_type_overflow=%" PRIu32,
             summary.first_sequence, summary.next_sequence, summary.overwritten,
             summary.other_error_types);
    emit(io, context, line);
    slashvibe_tx_usb_diag_event_t event;
    if (slashvibe_tx_usb_runtime_read_first_open(false, &event))
        emit_diag_event(io, context, "first", &event);
    if (slashvibe_tx_usb_runtime_read_first_open(true, &event))
        emit_diag_event(io, context, "first_no_mem", &event);
    emit_native_events(io, context);
    emit_diag_descriptors(io, context);
    for (uint32_t sequence = summary.first_sequence; sequence < summary.next_sequence; ++sequence) {
        if (slashvibe_tx_usb_runtime_read_diag_event(sequence, &event))
            emit_diag_event(io, context, "event", &event);
        else {
            snprintf(line, sizeof(line), "SVDBG:TXUSB DIAG event_lost seq=%" PRIu32, sequence);
            emit(io, context, line);
        }
    }
    emit(io, context, "SVDBG:TXUSB DIAG END");
}

esp_err_t slashvibe_tx_usb_command_run(
    const char *arg,
    const slashvibe_debug_command_io_t *io,
    void *user_ctx)
{
    if (arg == NULL) return ESP_ERR_INVALID_ARG;
    if (strcmp(arg, "LOG") == 0) {
        const esp_err_t result = slashvibe_tx_usb_runtime_request_log();
        char line[96];
        snprintf(line, sizeof(line), "SVDBG:TXUSB LOG queued=%d result=%s",
                 result == ESP_OK, esp_err_to_name(result));
        emit(io, user_ctx, line);
        return result;
    }
    if (strcmp(arg, "DIAG") == 0) {
        slashvibe_tx_usb_runtime_status_t status;
        slashvibe_tx_usb_runtime_get_status(&status);
        emit_send_failure(io, user_ctx, "first", &status.first_send_failure);
        emit_send_failure(io, user_ctx, "last", &status.last_send_failure);
        emit_diagnostics(io, user_ctx);
        return ESP_OK;
    }
    if (strcmp(arg, "PAIR") == 0 || strncmp(arg, "PAIR ", 5u) == 0) {
        uint32_t range = 0u;
        bool valid = true;
        if (arg[4] != '\0') {
            const char *p = arg + 5;
            valid = *p != '\0';
            for (; valid && *p != '\0'; ++p) {
                if (*p < '0' || *p > '9') { valid = false; break; }
                range = range * 10u + (uint32_t)(*p - '0');
                if (range > SLASHVIBE_AC710_PAIR_HALL_RANGE_MAX_MV) valid = false;
            }
        }
        const esp_err_t result = valid ?
            slashvibe_ac710_pair_runtime_start_with_hall_range(range) : ESP_ERR_INVALID_ARG;
        char line[160];
        snprintf(line, sizeof(line), "SVDBG:TXUSB PAIR queued=%d result=%s",
                 result == ESP_OK, esp_err_to_name(result));
        emit(io, user_ctx, line);
        return result;
    }
    if (strcmp(arg, "PAIR_STATUS") == 0) {
        slashvibe_ac710_pair_runtime_status_t status;
        slashvibe_ac710_pair_runtime_get_status(&status);
        char line[320];
        snprintf(line, sizeof(line),
                 "SVDBG:TXUSB PAIR_STATUS state=%s active=%d rx_confirmed=%d tx_confirmed=%d "
                 "failure=%s bridge_error=%u queue_drops=%" PRIu32 " elapsed_ms=%" PRIu32
                 " result=%s",
                 pair_state_name(status.state), status.active, status.rx_confirmed,
                 status.tx_confirmed, pair_failure_name(status.failure),
                 (unsigned int)status.bridge_error, status.queue_drops,
                 status.elapsed_ms, esp_err_to_name(status.result));
#if !CONFIG_SLASHVIBE_BOARD_REAL_V7_BOE_3_97_NO_SMALL
        /* The Mac uses field presence to detect Hall range support. Omit it on V7. */
        const size_t used = strlen(line);
        snprintf(line + used, sizeof(line) - used, " requested_hall_range_mv=%" PRIu32,
                 status.requested_hall_range_mv);
#endif
        emit(io, user_ctx, line);
        return ESP_OK;
    }
    if (SLASHVIBE_TX_USB_SHIPPING_SUPPORTED && strcmp(arg, "SHIP_STATUS") == 0) {
        slashvibe_tx_usb_runtime_status_t status;
        slashvibe_tx_usb_runtime_get_status(&status);
        const slashvibe_tx_usb_ship_status_t *ship = &status.session.shipping;
        char line[256];
        snprintf(line, sizeof(line),
            "SVDBG:TXUSB SHIP_STATUS pending=%d confirmed=%d op=%u outcome=%u state=%u result=%u guarded=%d generation=%lu",
            ship->pending, ship->valid && ship->result == 0u, ship->operation,
            ship->outcome, ship->state, ship->result, ship->maintenance_blocked,
            (unsigned long)ship->generation);
        emit(io, user_ctx, line);
        return ESP_OK;
    }
    const bool shipping = SLASHVIBE_TX_USB_SHIPPING_SUPPORTED &&
        (strcmp(arg, "SHIP_QUERY") == 0 ||
         strcmp(arg, "SHIP_ARM") == 0 || strcmp(arg, "SHIP_CANCEL") == 0);
    if (!shipping && strcmp(arg, "STATUS") != 0 && strcmp(arg, "TEST") != 0 &&
        strcmp(arg, "PING") != 0 && strcmp(arg, "QUERY") != 0) {
#if SLASHVIBE_TX_USB_SHIPPING_SUPPORTED
        emit(io, user_ctx,
             "SVDBG:TXUSB usage=TXUSB STATUS|PING|QUERY|TEST|DIAG|LOG|PAIR [hall_range_mv=0..3290]|PAIR_STATUS|SHIP_QUERY|SHIP_ARM|SHIP_CANCEL|SHIP_STATUS");
#else
        /* Older Mac apps probe SHIP_STATUS before pairing. The usage reply signals no shipping mode. */
        emit(io, user_ctx, "SVDBG:TXUSB usage=TXUSB STATUS|PING|QUERY|TEST|DIAG|PAIR|PAIR_STATUS"
#if CONFIG_DEBUG_LOG_ENABLE || CONFIG_SLASHVIBE_TX_USB_LOG_READ
             "|LOG"
#endif
        );
#endif
        return ESP_ERR_INVALID_ARG;
    }

    /* TX USB is intentionally lazy: asking for TX maintenance is what starts
     * the host. P4 power-on and UI startup never depend on this result. */
    const esp_err_t start_result = slashvibe_tx_usb_runtime_init();
    if (start_result != ESP_OK) {
        char line[112];
        snprintf(line, sizeof(line),
                 "SVDBG:TXUSB start=0 result=%s P4_operational=1",
                 esp_err_to_name(start_result));
        emit(io, user_ctx, line);
        return start_result;
    }
    if (shipping) {
        const uint8_t operation = strcmp(arg, "SHIP_ARM") == 0 ? SLASHVIBE_TX_USB_SHIP_ARM :
            strcmp(arg, "SHIP_CANCEL") == 0 ? SLASHVIBE_TX_USB_SHIP_CANCEL : SLASHVIBE_TX_USB_SHIP_QUERY;
        const esp_err_t result = slashvibe_tx_usb_runtime_request_shipping(operation);
        char line[144];
        snprintf(line, sizeof(line), "SVDBG:TXUSB SHIP queued=%d op=%u result=%s confirmed=0",
            result == ESP_OK, operation, esp_err_to_name(result));
        emit(io, user_ctx, line);
        return result;
    }
    if (strcmp(arg, "PING") == 0) {
        const esp_err_t result = slashvibe_tx_usb_runtime_request_ping();
        char line[96];
        snprintf(line, sizeof(line), "SVDBG:TXUSB PING queued=%d result=%s",
                 result == ESP_OK, esp_err_to_name(result));
        emit(io, user_ctx, line);
        return result;
    }
    if (strcmp(arg, "QUERY") == 0) {
        const uint8_t query[] = {SLASHVIBE_TX_USB_OTA_OP_QUERY};
        const esp_err_t result = slashvibe_tx_usb_runtime_send_ota(
            query, sizeof(query));
        char line[96];
        snprintf(line, sizeof(line), "SVDBG:TXUSB QUERY queued=%d result=%s",
                 result == ESP_OK, esp_err_to_name(result));
        emit(io, user_ctx, line);
        return result;
    }
    slashvibe_tx_usb_runtime_status_t status;
    slashvibe_tx_usb_runtime_get_status(&status);
    const uint32_t avg = status.session.ping_replies == 0u ? 0u :
        (uint32_t)(status.session.rtt_sum_us / status.session.ping_replies);
    char line[768];
    if (strcmp(arg, "TEST") == 0) {
        const bool enumeration_pass =
            status.usb_device_ever_seen || status.session.enumerated;
        snprintf(line, sizeof(line),
                 "SVDBG:TXUSB TEST result=%s link=%s power=%d host=%d present=%d seen=%d enum_count=%" PRIu32 " vid=%04x pid=%04x addr=%u speed=%s class=%02x/%02x/%02x interfaces=%u cdc=%d protocol=%d desc_error=%" PRIu32,
                 test_result(&status),
                 enumeration_pass ? "ENUM_OK" : "UNPROVEN",
                 status.session.power_ready, status.host_installed,
                 status.usb_device_present, status.usb_device_ever_seen,
                 status.usb_enumerations, status.usb_device_vid,
                 status.usb_device_pid, status.usb_device_address,
                 speed_name(status.usb_device_speed), status.usb_device_class,
                 status.usb_device_subclass, status.usb_device_protocol,
                 status.usb_device_interfaces, status.session.enumerated,
                 status.session.protocol_ready, status.usb_descriptor_errors);
        emit(io, user_ctx, line);
        return ESP_OK;
    }
    snprintf(line, sizeof(line),
                 "SVDBG:TXUSB state=%s enabled=%d hw26_27=%d started=%d active=%d host=%d cdc=%d dtr_rts=%d vid=%04x pid=%04x pid_any=%d power=%d enum=%d protocol=%d usb_now=%d usb_seen=%d usb_count=%" PRIu32 " usb_last=%04x:%04x/%s/class%02x/if%u desc_error=%" PRIu32 " open=%" PRIu32 "/%" PRIu32 "/0x%x dtr_error=0x%x disconnect=%" PRIu32 " close=%d/%" PRIu32 "/%" PRIu32 "/%" PRIu32 " cdc_error=%" PRIu32 " ping_sent=%" PRIu32 " reply=%" PRIu32 " timeout=%" PRIu32 " crc=%" PRIu32 " frame=%" PRIu32 " protocol_error=%" PRIu32 " sequence_gap=%" PRIu32 " tx_error=%" PRIu32 " rx_drop=%" PRIu32 " ping_q_full=%" PRIu32 " power_fault=%" PRIu32 " rtt_us_min_avg_max=%" PRIu32 "/%" PRIu32 "/%" PRIu32,
             state_name(status.session.state), status.feature_enabled,
             status.hardware_confirmed, status.runtime_started,
             status.activated,
             status.host_installed, status.cdc_driver_installed,
             status.dtr_rts_asserted, status.configured_vid,
             status.configured_pid, status.pid_wildcard,
             status.session.power_ready, status.session.enumerated,
             status.session.protocol_ready, status.usb_device_present,
             status.usb_device_ever_seen, status.usb_enumerations,
             status.usb_device_vid, status.usb_device_pid,
             speed_name(status.usb_device_speed), status.usb_device_class,
             status.usb_device_interfaces, status.usb_descriptor_errors,
             status.open_attempts,
             status.open_errors, (unsigned int)status.last_cdc_open_error,
             (unsigned int)status.last_control_line_error,
             status.session.disconnects,
             status.close_pending, status.close_attempts,
             status.close_retries, status.close_errors,
             status.cdc_transfer_errors,
             status.session.pings_sent, status.session.ping_replies,
             status.session.ping_timeouts, status.session.crc_errors,
             status.session.frame_errors, status.session.protocol_errors,
             status.session.sequence_gaps, status.session.tx_errors,
             status.rx_queue_drops, status.ping_queue_full,
             status.session.power_faults, status.session.rtt_min_us, avg,
             status.session.rtt_max_us);
    emit(io, user_ctx, line);
    return ESP_OK;
}
