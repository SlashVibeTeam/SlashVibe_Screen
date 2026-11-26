#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "slashvibe_ui_asset_boot.h"
#include "slashvibe_ui_asset_metadata.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    sv_ui_asset_boot_status_t ui_assets;
    sv_ui_asset_metadata_state_t ui_metadata_state[2];
    sv_ui_asset_metadata_record_t ui_metadata[2];
    const char *fw_mode;
    const char *diag_protocol;
    const char *board_profile;
    const char *main_lcd_profile;
    const char *small_lcd_state;
    const char *usb_audio_state;
    const char *audio_diag_state;
    const char *speaker_backend;
    const char *pogo_state;
    const char *usb_product;
    const char *usb_serial;
    const char *app_name;
    const char *selected_app;
    const char *app_version;
    const char *app_idf_version;
    const char *app_date;
    const char *app_time;
    char app_elf_sha256[65];
    const char *reset_name;
    const char *stage;
    const char *display_phase_name;
    const char *ota_partition;
    const char *ota_running_state;
    const char *ota_last_invalid_partition;
    const char *ui_page_name;
    const char *running_partition_label;
    const char *configured_partition_label;
    const char *next_partition_label;
    uint32_t running_partition_address;
    uint32_t configured_partition_address;
    uint32_t next_partition_address;
    uint32_t uptime_ms;
    uint32_t heap_free;
    uint32_t heap_internal;
    uint32_t heap_minimum;
    uint32_t heap_internal_largest;
    uint32_t heap_internal_minimum;
    uint32_t heap_psram;
    uint32_t heap_psram_largest;
    uint32_t heap_psram_minimum;
    uint32_t display_phase;
    uint32_t jpeg_received;
    uint32_t jpeg_decoded;
    uint32_t jpeg_submitted;
    uint32_t jpeg_busy_drops;
    uint32_t jpeg_decode_errors;
    const char *jpeg_enter_step;
    int jpeg_enter_error;
    uint32_t ota_expected_size;
    uint32_t ota_written;
    uint32_t perf_fps10;
    uint32_t perf_low10;
    uint32_t perf_avg_ms10;
    uint32_t perf_max_ms10;
    uint32_t mic_connection_epoch;
    uint32_t mic_route_revision;
    uint32_t mic_route_generation;
    uint32_t mic_buffered_samples;
    uint32_t mic_uart_rx_records;
    uint32_t mic_uart_rx_bytes;
    uint32_t mic_uart_read_errors;
    uint32_t mic_uart_partial_record_bytes;
    uint32_t mic_i2s_frames;
    uint32_t mic_i2s_input_rate;
    uint32_t mic_raw_slot_samples;
    uint32_t mic_raw_left_nonzero;
    uint32_t mic_raw_right_nonzero;
    uint32_t mic_raw_left_peak;
    uint32_t mic_raw_right_peak;
    uint32_t mic_pcm_samples;
    uint32_t mic_pcm_nonzero;
    uint32_t mic_pcm_peak;
    uint32_t speaker_ready;
    uint32_t speaker_frames;
    uint32_t speaker_dropped;
    uint32_t speaker_write_errors;
    uint32_t speaker_last_error;
    uint32_t uac_speaker_usb_bytes;
    uint32_t uac_speaker_fifo_need_peak;
    uint32_t uac_speaker_feedback_packets;
    uint32_t uac_speaker_feedback_value;
    uint32_t uac_speaker_received;
    uint32_t uac_speaker_written;
    uint32_t uac_speaker_peak;
    uint32_t uac_speaker_errors;
    uint32_t uac_speaker_last_error;
    uint32_t uac_full_batches;
    uint32_t uac_short_batches;
    uint32_t uac_retries;
    uint32_t uac_recovered;
    uint32_t uac_max_refill_gap_us;
    uint32_t uac_tx_queue_overflows;
    uint32_t uac_timeout_stage;
    uint32_t uac_timeout_requested;
    uint32_t uac_timeout_written;
    uint32_t uac_timeout_lock_us;
    uint32_t uac_timeout_elapsed_us;
    uint32_t uac_timeout_dma_waits;
    uint32_t uac_timeout_dma_completions;

    uint32_t mic_i2s_timeouts;
    uint32_t mic_i2s_read_errors;
    uint32_t mic_audio_pool_exhaustions;
    uint32_t mic_audio_ready_overflows;
    uint32_t mic_audio_preroll_evictions;
    uint32_t mic_audio_consumer_conflicts;
    uint32_t mic_uac_underflows;
    uint32_t mic_uac_discontinuities;
    uint32_t mic_sequence_gaps;
    uint32_t mic_control_event_overflows;
    uint32_t mic_uart_frame_errors;
    uint32_t mic_uart_cobs_errors;
    uint32_t mic_uart_oversize_records;
    uint32_t mic_uart_short_records;
    uint32_t mic_uart_version_errors;
    uint32_t mic_uart_channel_errors;
    uint32_t mic_uart_sequence_errors;
    uint32_t mic_uart_length_errors;
    uint32_t mic_uart_crc_errors;
    uint32_t mic_control_payload_errors;
    uint32_t mic_status_records;
    uint32_t mic_last_uart_activity_ms;
    uint32_t mic_uart_stack_low_water_bytes;
    uint32_t mic_i2s_stack_low_water_bytes;
    uint8_t mic_audio_consumer;
    int mic_control_start_result;
    int mic_audio_start_result;
    uint32_t settings_revision;
    const char *settings_persistence;
    uint32_t settings_load_errors;
    uint32_t settings_save_errors;
    esp_err_t settings_query_result;
    uint16_t usb_vid;
    uint16_t usb_pid;
    int32_t ui_scroll_y;
    int reset_reason;
    bool tinyusb_installed;
    bool mounted;
    bool cdc_connected;
    bool usb_audio_streaming;
    bool mic_started;
    bool mic_session_ready;
    bool mic_route_running;
    bool main_display_started;
    bool small_lcd_started;
    bool display_animation_paused;
    bool ota_active;
    bool ota_finished;
    bool ota_pending_verify;
    bool ota_health_monitor_started;
    bool ota_recovery_detected;
    bool ota_recovery_notice_pending;
    bool perf_overlay_enabled;
    bool pogo_supported;
    bool pogo_initialized;
    bool pogo_output_enabled;
    bool pogo_fault_active;
    bool pogo_fault_latched;
    int pogo_en_gpio;
    int pogo_fault_gpio;
    uint8_t ui_page;
    uint8_t ui_focus;
    uint8_t ui_count;
} slashvibe_device_command_status_t;

typedef void (*slashvibe_device_command_emit_cb_t)(const char *line, void *user_ctx);
typedef enum {
    SV_DEVICE_QUERY_ID,
    SV_DEVICE_QUERY_HEALTH,
    SV_DEVICE_QUERY_STATUS,
    SV_DEVICE_QUERY_OTA,
    SV_DEVICE_QUERY_HEAP,
    SV_DEVICE_QUERY_AUDIO,
    SV_DEVICE_QUERY_DISPLAY,
    SV_DEVICE_QUERY_SETTINGS,
    SV_DEVICE_QUERY_POGO,
} sv_device_query_t;

typedef void (*slashvibe_device_command_status_cb_t)(sv_device_query_t query,
                                                     slashvibe_device_command_status_t *status,
                                                     void *user_ctx);

typedef struct {
    slashvibe_device_command_emit_cb_t emit;
} slashvibe_device_command_io_t;

typedef struct {
    slashvibe_device_command_status_cb_t get_status;
} slashvibe_device_command_ops_t;

esp_err_t slashvibe_device_command_handle(const char *cmd,
                                          const slashvibe_device_command_io_t *io,
                                          const slashvibe_device_command_ops_t *ops,
                                          void *user_ctx);

#ifdef __cplusplus
}
#endif
