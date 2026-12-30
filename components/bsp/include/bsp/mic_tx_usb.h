#pragma once

#include "esp_err.h"
#include "slashvibe_tx_usb_session.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool (*other_maintenance_active)(void);
    void (*write_formatted)(const char *format, ...);
} bsp_mic_tx_usb_platform_t;
/* During the startup phase, serial binding and replication are performed. The query that occupies space must be bounded; logs can be omitted, and no other CDC writers are created.
 * The same entry can be retried; it does not change during operation. Requests for shipping are prohibited if it is not bound. */
esp_err_t bsp_mic_tx_usb_configure_platform(const bsp_mic_tx_usb_platform_t *platform);

#define SLASHVIBE_TX_USB_DIAG_EVENTS 32u
#define SLASHVIBE_TX_USB_DIAG_ERROR_TYPES 8u
#define SLASHVIBE_TX_USB_DIAG_CONFIG_BYTES 256u
#define SLASHVIBE_TX_USB_DIAG_READ_BYTES 24u

typedef enum {
    SLASHVIBE_TX_USB_DIAG_PREPARE = 1,
    SLASHVIBE_TX_USB_DIAG_ACTIVATE,
    SLASHVIBE_TX_USB_DIAG_DEVICE_SEEN,
    SLASHVIBE_TX_USB_DIAG_HOST_COUNT,
    SLASHVIBE_TX_USB_DIAG_OPEN,
    SLASHVIBE_TX_USB_DIAG_DTR,
    SLASHVIBE_TX_USB_DIAG_CDC_DISCONNECT,
    SLASHVIBE_TX_USB_DIAG_CDC_ERROR,
    SLASHVIBE_TX_USB_DIAG_HOST_ERROR,
    SLASHVIBE_TX_USB_DIAG_NO_CLIENTS,
    SLASHVIBE_TX_USB_DIAG_ALL_FREE,
} slashvibe_tx_usb_diag_kind_t;

/* One event per read: never copy the entire PSRAM ring to a task stack. */
typedef struct {
    uint32_t sequence, at_ms, internal_free, internal_largest;
    uint32_t kind;
    esp_err_t result;
    uint32_t detail;
    uint32_t attempt, stage, elapsed_ms, device_count;
    uint32_t matched_address, config_length;
} slashvibe_tx_usb_diag_event_t;

typedef struct {
    esp_err_t result;
    uint32_t count;
} slashvibe_tx_usb_diag_error_t;

typedef struct {
    uint32_t first_sequence, next_sequence, overwritten;
    uint32_t open_failures, open_no_mem, other_error_types;
    uint32_t host_errors, no_clients;
    uint32_t internal_free, internal_largest;
    bool first_open_valid, first_no_mem_valid;
    slashvibe_tx_usb_diag_error_t errors[SLASHVIBE_TX_USB_DIAG_ERROR_TYPES];
} slashvibe_tx_usb_diag_summary_t;

typedef struct {
    uint32_t generation, at_ms, address;
    uint32_t device_length, device_stored, config_length, config_stored;
    esp_err_t device_result, config_result;
} slashvibe_tx_usb_diag_descriptor_t;

/* All diagnostic APIs are passive, bounded reads; none install/activate USB. */
void slashvibe_tx_usb_runtime_get_diag(slashvibe_tx_usb_diag_summary_t *out);
bool slashvibe_tx_usb_runtime_read_diag_event(uint32_t sequence,
                                            slashvibe_tx_usb_diag_event_t *out);
bool slashvibe_tx_usb_runtime_read_first_open(bool no_mem,
                                            slashvibe_tx_usb_diag_event_t *out);
void slashvibe_tx_usb_runtime_get_descriptor(slashvibe_tx_usb_diag_descriptor_t *out);
size_t slashvibe_tx_usb_runtime_read_descriptor(uint32_t generation, bool config,
                                              size_t offset, uint8_t *out,
                                              size_t capacity);
const char *slashvibe_tx_usb_runtime_open_stage_name(uint32_t stage);

/* Fixed-size RAM evidence. stage: 1=queue rejection, 2=USB write. A write
 * error does not prove that zero bytes reached TX; reconcile before replay. */
typedef struct {
    bool valid;
    uint8_t stage, op;
    uint16_t wire_sequence;
    esp_err_t result;
    uint32_t at_ms, elapsed_us, budget_ms, request_id, offset, wire_length;
} slashvibe_tx_usb_send_failure_t;

typedef struct {
    bool feature_enabled;
    bool hardware_confirmed;
    bool runtime_started;
    bool activated;
    bool host_installed;
    bool cdc_driver_installed;
    bool dtr_rts_asserted;
    bool pid_wildcard;
    bool usb_device_present;
    bool usb_device_ever_seen;
    uint16_t configured_vid;
    uint16_t configured_pid;
    uint16_t usb_device_vid;
    uint16_t usb_device_pid;
    uint8_t usb_device_address;
    uint8_t usb_device_speed;
    uint8_t usb_device_class;
    uint8_t usb_device_subclass;
    uint8_t usb_device_protocol;
    uint8_t usb_device_interfaces;
    uint32_t start_errors;
    uint32_t open_attempts;
    uint32_t open_errors;
    uint32_t dtr_rts_errors;
    esp_err_t last_cdc_open_error;
    esp_err_t last_control_line_error;
    uint32_t close_attempts;
    uint32_t close_retries;
    uint32_t close_errors;
    uint32_t cdc_transfer_errors;
    uint32_t usb_enumerations;
    uint32_t usb_descriptor_errors;
    uint32_t rx_queue_drops;
    uint32_t ping_queue_full;
    bool pair_active;
    uint32_t pair_queue_full;
    uint32_t pair_queue_drops;
    uint32_t pair_tx_errors;
    bool close_pending;
    slashvibe_tx_usb_send_failure_t first_send_failure, last_send_failure;
    slashvibe_tx_usb_send_failure_t last_ota_send_failure;
    slashvibe_tx_usb_session_status_t session;
} slashvibe_tx_usb_runtime_status_t;

typedef void (*slashvibe_tx_usb_ota_status_cb_t)(
    const slashvibe_tx_usb_ota_status_t *status,
    uint32_t request_id,
    void *context);
/* Called by the existing USB worker, outside its lock. Copy and return false
 * on bounded-queue overflow; never call the bridge on this reader thread. */
typedef bool (*slashvibe_tx_usb_pair_cb_t)(const uint8_t payload[8], void *context);
esp_err_t slashvibe_tx_usb_runtime_pair_claim(void);
void slashvibe_tx_usb_runtime_pair_release(void);
esp_err_t slashvibe_tx_usb_runtime_send_pair(const uint8_t payload[8]);
void slashvibe_tx_usb_runtime_set_pair_callback(
    slashvibe_tx_usb_pair_cb_t callback, void *context);

/* Install controller resources before TinyUSB starts, without opening TX. */
esp_err_t slashvibe_tx_usb_runtime_prepare(void);
/* Activate TX enumeration/handshake on explicit maintenance demand. */
esp_err_t slashvibe_tx_usb_runtime_init(void);
/* Terminal for the current boot. Charging/POGO VBUS is untouched; call init
 * again only after a device reboot. */
esp_err_t slashvibe_tx_usb_runtime_stop(void);
esp_err_t slashvibe_tx_usb_runtime_request_ping(void);

typedef struct {
    uint32_t request_id;        /* P4 is the local identifier, which does not change the line protocol. */
    uint32_t generation;        /* Current USB enumeration level. */
    uint32_t disconnects;
    uint32_t reply_count;
    uint16_t wire_sequence;     /* The outer serial number from which the request was issued. */
    uint8_t inner_sequence;     /* PING is used to display the serial number of the PING response. */
} bsp_mic_tx_usb_ping_receipt_t;
/* Reuse the existing worker's PING once; the required port must be online and the handshake must be completed. Do not start/stop the port.
 * timeout_ms ranges from 1 to 15000, including queuing, sending, and responding; concurrent probing or existing PING returns are busy.
 * Only replies that are from the same connection, successfully sent, and have matching sequence numbers will be returned to ESP_OK. No automatic replaying is performed.
 * Backend task invocation; must not be called by the USB worker or callback. out is not retained asynchronously. */
esp_err_t bsp_mic_tx_usb_probe_ping(uint32_t timeout_ms, bsp_mic_tx_usb_ping_receipt_t *out);

#define BSP_MIC_TX_USB_CONTROL_MIN_TIMEOUT_MS 100
#define BSP_MIC_TX_USB_CONTROL_TIMEOUT_MS 1000
#define BSP_MIC_TX_USB_CONTROL_MAX_TIMEOUT_MS 3000

/* Check the AC710 handshake and connection without starting USB or claiming the link. */
bool bsp_mic_tx_usb_control_connected(void);

/* Background tasks only. Never call from the USB worker or a callback.
 * The single TX worker uses a monotonic deadline_ms with 1..3000 ms left, including queueing.
 * is_current must remain valid and nonblocking. Copy the request on entry and write outputs
 * only during the call. A matched reply can outlive TX disconnect for the same host generation.
 * Only ESP_OK delivers a reply. On failure, issued means TX may have acted. */
esp_err_t bsp_mic_tx_usb_control_exchange(const slashvibe_tx_usb_control_frame_t *request,
    uint32_t deadline_ms, uint32_t generation, bool (*is_current)(uint32_t generation),
    slashvibe_tx_usb_control_frame_t *reply, bool *issued);

esp_err_t slashvibe_tx_usb_runtime_send_ota(const uint8_t *payload,
                                            uint16_t payload_length);
/* Local correlation only; neither the wire format nor USB ownership changes. */
esp_err_t slashvibe_tx_usb_runtime_send_ota_tracked(const uint8_t *payload,
    uint16_t payload_length, uint32_t *request_id);
esp_err_t slashvibe_tx_usb_runtime_request_log(void);
esp_err_t slashvibe_tx_usb_runtime_request_shipping(uint8_t operation);
void slashvibe_tx_usb_runtime_set_ota_status_callback(
    slashvibe_tx_usb_ota_status_cb_t callback,
    void *context);
void slashvibe_tx_usb_runtime_get_status(
    slashvibe_tx_usb_runtime_status_t *status);

/* Whether the controller (TX) sits on the dock, judged from the passive USB
 * host device count. UNKNOWN while POGO power is off, faulted, cooling down
 * or settling, before the first enumeration grace has passed, and on builds
 * without the TX USB runtime. A docked TX that fails to enumerate reads as
 * UNDOCKED. Never activates the TX maintenance runtime. */
typedef enum {
    SLASHVIBE_TX_USB_DOCK_UNKNOWN = 0,
    SLASHVIBE_TX_USB_DOCK_UNDOCKED,
    SLASHVIBE_TX_USB_DOCK_DOCKED,
} slashvibe_tx_usb_dock_state_t;

typedef struct {
    slashvibe_tx_usb_dock_state_t state;
    uint32_t changed_ms; /* esp_timer ms when state last changed; 0 = since boot */
} slashvibe_tx_usb_dock_t;

void slashvibe_tx_usb_runtime_get_dock(slashvibe_tx_usb_dock_t *out);

#ifdef __cplusplus
}
#endif
