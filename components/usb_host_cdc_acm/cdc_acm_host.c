/*
 * SPDX-FileCopyrightText: 2015-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/queue.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"
#include "soc/soc_caps.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_system.h"

#include "usb/usb_host.h"
#include "usb/cdc_acm_host.h"
#include "cdc_host_descriptor_parsing.h"
#include "cdc_host_common.h"
#include "cdc_host_acm_compliant.h"

static const char *TAG = "cdc_acm";

// Control transfer constants
#define CDC_ACM_CTRL_TRANSFER_SIZE (64)   // All standard CTRL requests and responses fit in this size

#if CONFIG_IDF_TARGET_LINUX
#define CDC_ACM_CTRL_TIMEOUT_MS    (1000) // To shorten transfer timeout errors on the linux target
#else
#define CDC_ACM_CTRL_TIMEOUT_MS    (5000) // Every CDC device should be able to respond to CTRL transfer in 5 seconds
#endif // CONFIG_IDF_TARGET_LINUX

// CDC-ACM spinlock
static portMUX_TYPE cdc_acm_lock = portMUX_INITIALIZER_UNLOCKED;
#define CDC_ACM_ENTER_CRITICAL()   portENTER_CRITICAL(&cdc_acm_lock)
#define CDC_ACM_EXIT_CRITICAL()    portEXIT_CRITICAL(&cdc_acm_lock)

static uint32_t cdc_lib_events_epoch;

void cdc_acm_host_notify_lib_events_processed(void)
{
    CDC_ACM_ENTER_CRITICAL();
    cdc_lib_events_epoch++;
    CDC_ACM_EXIT_CRITICAL();
}

// Independent fixed-size snapshots: readers never take the open/close mutex.
static portMUX_TYPE cdc_diag_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t cdc_open_attempt;
static cdc_acm_host_open_diagnostics_t cdc_open_diagnostics;
static cdc_acm_host_event_diagnostics_t cdc_event_diagnostics;

typedef struct {
    cdc_acm_host_open_diagnostics_t value;
    TickType_t started;
} cdc_open_diag_context_t;

static cdc_open_diag_context_t cdc_open_diag_begin(void)
{
    cdc_open_diag_context_t diag = {
        .value.stage = CDC_ACM_HOST_OPEN_STAGE_VALIDATE,
        .started = xTaskGetTickCount(),
    };
    portENTER_CRITICAL(&cdc_diag_lock);
    diag.value.attempt = ++cdc_open_attempt;
    portEXIT_CRITICAL(&cdc_diag_lock);
    return diag;
}

static void cdc_open_diag_finish(cdc_open_diag_context_t *diag, esp_err_t result)
{
    // A search may have swallowed a more specific USB error before timing out.
    if (diag->value.result == ESP_OK) {
        diag->value.result = result;
    }
    diag->value.elapsed_ms = pdTICKS_TO_MS(xTaskGetTickCount() - diag->started);
    portENTER_CRITICAL(&cdc_diag_lock);
    cdc_open_diagnostics = diag->value;
    portEXIT_CRITICAL(&cdc_diag_lock);
}

static void cdc_open_diag_search_error(cdc_open_diag_context_t *diag,
                                      uint32_t stage, esp_err_t result)
{
    if (diag->value.result == ESP_OK) {
        diag->value.stage = stage;
        diag->value.result = result;
    }
}

static void cdc_open_diag_matched(cdc_open_diag_context_t *diag, uint8_t address)
{
    // Earlier nonmatching/disappearing candidates no longer determine this open.
    diag->value.result = ESP_OK;
    diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_FIND;
    diag->value.matched_address = address;
    if (diag->value.device_count == 0) {
        diag->value.device_count = 1;
    }
}

esp_err_t cdc_acm_host_get_open_diagnostics(cdc_acm_host_open_diagnostics_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&cdc_diag_lock);
    *out = cdc_open_diagnostics;
    portEXIT_CRITICAL(&cdc_diag_lock);
    return ESP_OK;
}

const char *cdc_acm_host_open_stage_name(uint32_t stage)
{
    switch (stage) {
    case CDC_ACM_HOST_OPEN_STAGE_IDLE: return "IDLE";
    case CDC_ACM_HOST_OPEN_STAGE_VALIDATE: return "VALIDATE";
    case CDC_ACM_HOST_OPEN_STAGE_FIND: return "FIND";
    case CDC_ACM_HOST_OPEN_STAGE_ALLOC_DEVICE: return "ALLOC_DEVICE";
    case CDC_ACM_HOST_OPEN_STAGE_USB_OPEN: return "USB_OPEN";
    case CDC_ACM_HOST_OPEN_STAGE_DEVICE_DESCRIPTOR: return "DEVICE_DESCRIPTOR";
    case CDC_ACM_HOST_OPEN_STAGE_DEVICE_INFO: return "DEVICE_INFO";
    case CDC_ACM_HOST_OPEN_STAGE_CONFIG_DESCRIPTOR: return "CONFIG_DESCRIPTOR";
    case CDC_ACM_HOST_OPEN_STAGE_PARSE: return "PARSE";
    case CDC_ACM_HOST_OPEN_STAGE_ALLOC_TRANSFERS: return "ALLOC_TRANSFERS";
    case CDC_ACM_HOST_OPEN_STAGE_CLAIM_DATA: return "CLAIM_DATA";
    case CDC_ACM_HOST_OPEN_STAGE_SUBMIT_DATA: return "SUBMIT_DATA";
    case CDC_ACM_HOST_OPEN_STAGE_CLAIM_NOTIF: return "CLAIM_NOTIF";
    case CDC_ACM_HOST_OPEN_STAGE_SUBMIT_NOTIF: return "SUBMIT_NOTIF";
    case CDC_ACM_HOST_OPEN_STAGE_SUCCESS: return "SUCCESS";
    case CDC_ACM_HOST_OPEN_STAGE_CLEANUP_PENDING: return "CLEANUP_PENDING";
    default: return "UNKNOWN";
    }
}

esp_err_t cdc_acm_host_get_event_diagnostics(cdc_acm_host_event_diagnostics_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&cdc_diag_lock);
    *out = cdc_event_diagnostics;
    portEXIT_CRITICAL(&cdc_diag_lock);
    return ESP_OK;
}

// CDC-ACM events
#define CDC_ACM_TEARDOWN          BIT0
#define CDC_ACM_TEARDOWN_COMPLETE BIT1

// CDC-ACM driver object
typedef struct {
    usb_host_client_handle_t cdc_acm_client_hdl;        /*!< USB Host handle reused for all CDC-ACM devices in the system */
    SemaphoreHandle_t open_close_mutex;
    EventGroupHandle_t event_group;
    cdc_acm_new_dev_callback_t new_dev_cb;
    SLIST_HEAD(list_dev, cdc_dev_s) cdc_devices_list;   /*!< List of open pseudo devices */
    /* At most one unsuccessful open can own live USB resources. It is also
     * in cdc_devices_list, but never returned to the caller. New opens wait
     * for the client task to retire it instead of accumulating orphan URBs. */
    cdc_dev_t *failed_open;
    esp_err_t failed_open_cleanup_result;
} cdc_acm_obj_t;

static cdc_acm_obj_t *p_cdc_acm_obj = NULL;

/**
 * @brief Default CDC-ACM driver configuration
 *
 * This configuration is used when user passes NULL to config pointer during device open.
 */
static const cdc_acm_host_driver_config_t cdc_acm_driver_config_default = {
    .driver_task_stack_size = 4096,
    .driver_task_priority = 10,
    .xCoreID = 0,
    .new_dev_cb = NULL,
};

/**
 * @brief Notification received callback
 *
 * Notification (interrupt) IN transfer is submitted at the end of this function to ensure periodic poll of IN endpoint.
 *
 * @param[in] transfer Transfer that triggered the callback
 */
static void notif_xfer_cb(usb_transfer_t *transfer);

/**
 * @brief Data received callback
 *
 * Data (bulk) IN transfer is submitted at the end of this function to ensure continuous poll of IN endpoint.
 *
 * @param[in] transfer Transfer that triggered the callback
 */
static void in_xfer_cb(usb_transfer_t *transfer);

/**
 * @brief Data send callback
 *
 * Reused for bulk OUT and CTRL transfers
 *
 * @param[in] transfer Transfer that triggered the callback
 */
static void out_xfer_cb(usb_transfer_t *transfer);
static void ctrl_xfer_cb(usb_transfer_t *transfer);

/**
 * @brief USB Host Client event callback
 *
 * Handling of USB device connection/disconnection to/from root HUB.
 *
 * @param[in] event_msg Event message type
 * @param[in] arg Caller's argument (not used in this driver)
 */
static void usb_event_cb(const usb_host_client_event_msg_t *event_msg, void *arg);
static void cdc_acm_reap_failed_open(cdc_acm_obj_t *cdc_acm_obj);

static void cdc_acm_client_handle_events(cdc_acm_obj_t *cdc_acm_obj)
{
    CDC_ACM_ENTER_CRITICAL();
    const bool cleanup_pending = cdc_acm_obj->failed_open != NULL;
    CDC_ACM_EXIT_CRITICAL();
    /* A release can need another client pass even without another USB event.
     * Retrying outside handle_events also permits open from a user callback
     * to fail without waiting for that very callback to return. */
    usb_host_client_handle_events(cdc_acm_obj->cdc_acm_client_hdl,
        cleanup_pending ? pdMS_TO_TICKS(20) : portMAX_DELAY);
    cdc_acm_reap_failed_open(cdc_acm_obj);
}

/**
 * @brief Reset IN transfer
 *
 * In in_xfer_cb() we can modify IN transfer parameters, this function resets the transfer to its defaults
 *
 * @param[in] cdc_dev Pointer to CDC device
 */
static void cdc_acm_reset_in_transfer(cdc_dev_t *cdc_dev)
{
    assert(cdc_dev->data.in_xfer);
    usb_transfer_t *transfer = cdc_dev->data.in_xfer;
    uint8_t **ptr = (uint8_t **)(&(transfer->data_buffer));
    *ptr = cdc_dev->data.in_data_buffer_base;
    transfer->num_bytes = transfer->data_buffer_size;
    // This is a hotfix for IDF changes, where 'transfer->data_buffer_size' does not contain actual buffer length,
    // but *allocated* buffer length, which can be larger if CONFIG_HEAP_POISONING_COMPREHENSIVE is enabled
    transfer->num_bytes -= transfer->data_buffer_size % cdc_dev->data.in_mps;
}

/**
 * @brief CDC-ACM driver handling task
 *
 * USB host client registration and deregistration is handled here.
 *
 * @param[in] arg User's argument. Handle of a task that started this task.
 */
static void cdc_acm_client_task(void *arg)
{
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    cdc_acm_obj_t *cdc_acm_obj = p_cdc_acm_obj; // Make local copy of the driver's handle
    assert(cdc_acm_obj->cdc_acm_client_hdl);

    // Start handling client's events
    while (1) {
        cdc_acm_client_handle_events(cdc_acm_obj);
        EventBits_t events = xEventGroupGetBits(cdc_acm_obj->event_group);
        if (events & CDC_ACM_TEARDOWN) {
            break;
        }
    }

    ESP_LOGD(TAG, "Deregistering client");
    const esp_err_t deregister_result =
        usb_host_client_deregister(cdc_acm_obj->cdc_acm_client_hdl);
    if (deregister_result != ESP_OK) {
        ESP_LOGE(TAG, "Could not deregister USB host client: %s",
                 esp_err_to_name(deregister_result));
    }
    xEventGroupSetBits(cdc_acm_obj->event_group, CDC_ACM_TEARDOWN_COMPLETE);
    vTaskDelete(NULL);
}

/**
 * @brief Cancel transfer and reset endpoint
 *
 * This function will cancel ongoing transfer a reset its endpoint to ready state.
 *
 * @param[in] dev_hdl USB device handle
 * @param[in] transfer Transfer to be cancelled
 * @return esp_err_t
 */
static esp_err_t cdc_acm_reset_transfer_endpoint(usb_device_handle_t dev_hdl, usb_transfer_t *transfer)
{
    assert(dev_hdl);
    assert(transfer);

    ESP_RETURN_ON_ERROR(usb_host_endpoint_halt(dev_hdl, transfer->bEndpointAddress), TAG,);
    ESP_RETURN_ON_ERROR(usb_host_endpoint_flush(dev_hdl, transfer->bEndpointAddress), TAG,);
    usb_host_endpoint_clear(dev_hdl, transfer->bEndpointAddress);
    return ESP_OK;
}

/**
 * @brief Start CDC device
 *
 * After this call, USB host peripheral will continuously poll IN endpoints.
 *
 * @param cdc_dev
 * @param[in] event_cb  Device event callback
 * @param[in] in_cb     Data received callback
 * @param[in] user_arg  Optional user's argument, that will be passed to the callbacks
 * @return esp_err_t
 */
static esp_err_t cdc_acm_start(cdc_dev_t *cdc_dev, cdc_acm_host_dev_callback_t event_cb, cdc_acm_data_callback_t in_cb, void *user_arg, cdc_open_diag_context_t *diag)
{
    esp_err_t ret = ESP_OK;
    assert(cdc_dev);

    /* Allocated transfers are not USB-owned until submission succeeds. In
     * particular, a failed notification claim has no endpoint to reset. */
    cdc_dev->data_in_stopped = true;
    cdc_dev->notif_stopped = true;

    // Claim data interface and start polling its IN endpoint
    diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_CLAIM_DATA;
    ESP_GOTO_ON_ERROR(
        usb_host_interface_claim(
            p_cdc_acm_obj->cdc_acm_client_hdl,
            cdc_dev->dev_hdl,
            cdc_dev->data.intf_desc->bInterfaceNumber,
            cdc_dev->data.intf_desc->bAlternateSetting),
        err, TAG, "Could not claim interface");
    cdc_dev->data_intf_claimed = true;
    if (cdc_dev->data.in_xfer) {
        diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_SUBMIT_DATA;
        ESP_LOGD(TAG, "Submitting poll for BULK IN transfer");
        ESP_GOTO_ON_ERROR(usb_host_transfer_submit(cdc_dev->data.in_xfer),
                          err, TAG, "Could not submit BULK IN transfer");
        cdc_dev->data_in_stopped = false;
    }

    // If notification are supported, claim its interface and start polling its IN endpoint
    if (cdc_dev->notif.xfer) {
        if (cdc_dev->notif.intf_desc != cdc_dev->data.intf_desc) {
            diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_CLAIM_NOTIF;
            ESP_GOTO_ON_ERROR(
                usb_host_interface_claim(
                    p_cdc_acm_obj->cdc_acm_client_hdl,
                    cdc_dev->dev_hdl,
                    cdc_dev->notif.intf_desc->bInterfaceNumber,
                    cdc_dev->notif.intf_desc->bAlternateSetting),
                err, TAG, "Could not claim interface");
            cdc_dev->notif_intf_claimed = true;
        }
        ESP_LOGD(TAG, "Submitting poll for INTR IN transfer");
        diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_SUBMIT_NOTIF;
        ESP_GOTO_ON_ERROR(usb_host_transfer_submit(cdc_dev->notif.xfer),
                          err, TAG, "Could not submit INTR IN transfer");
        cdc_dev->notif_stopped = false;
    }

    // Everything OK, add the device into list and return
    CDC_ACM_ENTER_CRITICAL();
    /* Failed opens must never invoke the caller's callbacks/context after
     * returning an error. Publish callbacks only after all start steps pass. */
    cdc_dev->notif.cb = event_cb;
    cdc_dev->data.in_cb = in_cb;
    cdc_dev->cb_arg = user_arg;
    SLIST_INSERT_HEAD(&p_cdc_acm_obj->cdc_devices_list, cdc_dev, list_entry);
    CDC_ACM_EXIT_CRITICAL();
    return ret;

err:
    CDC_ACM_ENTER_CRITICAL();
    cdc_dev->closing = true; /* Stop callbacks from rearming BULK IN. */
    CDC_ACM_EXIT_CRITICAL();
    /* The open owner retains this object for client-task cleanup. Releasing
     * an interface here cannot drain a callback executing open itself. */
    return ret;
}

static void cdc_acm_transfers_free(cdc_dev_t *cdc_dev);
/**
 * @brief Helper function that releases resources claimed by CDC device
 *
 * Close underlying USB device, free device driver memory
 *
 * @note All interfaces claimed by this device must be release before calling this function
 * @param cdc_dev CDC device handle to be removed
 */
static void cdc_acm_device_remove(cdc_dev_t *cdc_dev)
{
    assert(cdc_dev);
    if (cdc_dev->intf_func.del) {
        cdc_dev->intf_func.del(cdc_dev);
    }
    cdc_acm_transfers_free(cdc_dev);
    free(cdc_dev->cdc_func_desc);
    // We don't check the error code of usb_host_device_close, as the close might fail, if someone else is still using the device (not all interfaces are released)
    usb_host_device_close(p_cdc_acm_obj->cdc_acm_client_hdl, cdc_dev->dev_hdl); // Gracefully continue on error
    free(cdc_dev);
}

/**
 * @brief Find and open USB device with requested VID/PID/dev_addr
 *
 * This function has two regular return paths:
 * 1. USB device with matching VID/PID/dev_addr is already opened by this driver: allocate new CDC device on top of the already opened USB device.
 * 2. USB device with matching VID/PID/dev_addr is NOT opened by this driver yet: poll USB connected devices until it is found.
 *
 * @note This function will block for timeout_ms, if the device is not enumerated at the moment of calling this function.
 * @param[in] dev_addr USB device address, or CDC_HOST_ANY_DEV_ADDR to ignore address
 * @param[in] vid Vendor ID, or CDC_HOST_ANY_VID to match any vendor ID
 * @param[in] pid Product ID, or CDC_HOST_ANY_PID to match any product ID
 * @param[in] timeout_ms Connection timeout [ms]
 * @param[out] dev CDC-ACM device
 * @return esp_err_t
 */
static esp_err_t cdc_acm_find_and_open_usb_device(uint8_t dev_addr, uint16_t vid, uint16_t pid, int timeout_ms, cdc_dev_t **dev, cdc_open_diag_context_t *diag)
{
    assert(p_cdc_acm_obj);
    assert(dev);

    diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_ALLOC_DEVICE;
    *dev = calloc(1, sizeof(cdc_dev_t));
    if (*dev == NULL) {
        return ESP_ERR_NO_MEM;
    }
    diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_FIND;

    // First, check list of already opened CDC devices
    ESP_LOGD(TAG, "Checking list of opened USB devices");
    cdc_dev_t *cdc_dev;
    SLIST_FOREACH(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry) {
        const usb_device_desc_t *device_desc;
        usb_device_info_t dev_info;
        const esp_err_t descriptor_result = usb_host_get_device_descriptor(cdc_dev->dev_hdl, &device_desc);
        if (descriptor_result != ESP_OK) {
            cdc_open_diag_search_error(diag, CDC_ACM_HOST_OPEN_STAGE_DEVICE_DESCRIPTOR, descriptor_result);
            continue;
        }
        const esp_err_t info_result = usb_host_device_info(cdc_dev->dev_hdl, &dev_info);
        if (info_result != ESP_OK) {
            cdc_open_diag_search_error(diag, CDC_ACM_HOST_OPEN_STAGE_DEVICE_INFO, info_result);
            continue;
        }
        if ((vid == device_desc->idVendor || vid == CDC_HOST_ANY_VID) &&
                (pid == device_desc->idProduct || pid == CDC_HOST_ANY_PID) &&
                (dev_addr == dev_info.dev_addr || dev_addr == CDC_HOST_ANY_DEV_ADDR)) {
            // Return path 1:
            (*dev)->dev_hdl = cdc_dev->dev_hdl;
            cdc_open_diag_matched(diag, dev_info.dev_addr);
            return ESP_OK;
        }
    }

    // Second, poll connected devices until new device is connected or timeout
    TickType_t timeout_ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    TimeOut_t connection_timeout;
    vTaskSetTimeOutState(&connection_timeout);

    do {
        ESP_LOGD(TAG, "Checking list of connected USB devices");
        uint8_t dev_addr_list[10];
        int num_of_devices;
        const esp_err_t list_result = usb_host_device_addr_list_fill(
            sizeof(dev_addr_list), dev_addr_list, &num_of_devices);
        if (list_result != ESP_OK) {
            // Unlike skipped candidates, list failure immediately ends the open.
            diag->value.stage = CDC_ACM_HOST_OPEN_STAGE_FIND;
            diag->value.result = list_result;
            free(*dev);
            *dev = NULL;
            return list_result;
        }
        if ((uint32_t)num_of_devices > diag->value.device_count) {
            diag->value.device_count = num_of_devices;
        }

        // Go through device address list and find the one we are looking for
        for (int i = 0; i < num_of_devices; i++) {
            usb_device_handle_t current_device;
            // Open USB device
            const esp_err_t open_result = usb_host_device_open(p_cdc_acm_obj->cdc_acm_client_hdl, dev_addr_list[i], &current_device);
            if (open_result != ESP_OK) {
                cdc_open_diag_search_error(diag, CDC_ACM_HOST_OPEN_STAGE_USB_OPEN, open_result);
                continue;
            }
            assert(current_device);
            const usb_device_desc_t *device_desc;
            const esp_err_t descriptor_result = usb_host_get_device_descriptor(current_device, &device_desc);
            if (descriptor_result != ESP_OK) {
                cdc_open_diag_search_error(diag, CDC_ACM_HOST_OPEN_STAGE_DEVICE_DESCRIPTOR, descriptor_result);
                usb_host_device_close(p_cdc_acm_obj->cdc_acm_client_hdl, current_device);
                continue;
            }
            if ((device_desc->bDeviceClass != USB_CLASS_HUB) &&
                    (vid == device_desc->idVendor || vid == CDC_HOST_ANY_VID) &&
                    (pid == device_desc->idProduct || pid == CDC_HOST_ANY_PID) &&
                    (dev_addr == dev_addr_list[i] || dev_addr == CDC_HOST_ANY_DEV_ADDR)) {
                // Return path 2:
                (*dev)->dev_hdl = current_device;
                cdc_open_diag_matched(diag, dev_addr_list[i]);
                return ESP_OK;
            }
            usb_host_device_close(p_cdc_acm_obj->cdc_acm_client_hdl, current_device);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    } while (xTaskCheckForTimeOut(&connection_timeout, &timeout_ticks) == pdFALSE);

    // Timeout was reached, clean-up
    free(*dev);
    *dev = NULL;
    return ESP_ERR_NOT_FOUND;
}

esp_err_t cdc_acm_host_install(const cdc_acm_host_driver_config_t *driver_config)
{
    CDC_ACM_CHECK(!p_cdc_acm_obj, ESP_ERR_INVALID_STATE);

    // Check driver configuration, use default if NULL is passed
    if (driver_config == NULL) {
        driver_config = &cdc_acm_driver_config_default;
    }

    // Allocate all we need for this driver
    esp_err_t ret;
    cdc_acm_obj_t *cdc_acm_obj = heap_caps_calloc(1, sizeof(cdc_acm_obj_t), MALLOC_CAP_DEFAULT);
    EventGroupHandle_t event_group = xEventGroupCreate();
    SemaphoreHandle_t mutex = xSemaphoreCreateMutex();
    TaskHandle_t driver_task_h = NULL;
    xTaskCreatePinnedToCore(
        cdc_acm_client_task, "USB-CDC", driver_config->driver_task_stack_size, NULL,
        driver_config->driver_task_priority, &driver_task_h, driver_config->xCoreID);

    if (cdc_acm_obj == NULL || driver_task_h == NULL || event_group == NULL || mutex == NULL) {
        ret = ESP_ERR_NO_MEM;
        goto err;
    }

    // Register USB Host client
    usb_host_client_handle_t usb_client = NULL;
    const usb_host_client_config_t client_config = {
        .is_synchronous = false,
        .max_num_event_msg = 3,
        .async.client_event_callback = usb_event_cb,
        .async.callback_arg = NULL
    };
    ESP_GOTO_ON_ERROR(usb_host_client_register(&client_config, &usb_client), err, TAG, "Failed to register USB host client");

    // Initialize CDC-ACM driver structure
    SLIST_INIT(&(cdc_acm_obj->cdc_devices_list));
    cdc_acm_obj->event_group = event_group;
    cdc_acm_obj->open_close_mutex = mutex;
    cdc_acm_obj->cdc_acm_client_hdl = usb_client;
    cdc_acm_obj->new_dev_cb = driver_config->new_dev_cb;

    // Between 1st call of this function and following section, another task might try to install this driver:
    // Make sure that there is only one instance of this driver in the system
    CDC_ACM_ENTER_CRITICAL();
    if (p_cdc_acm_obj) {
        // Already created
        ret = ESP_ERR_INVALID_STATE;
        CDC_ACM_EXIT_CRITICAL();
        goto client_err;
    } else {
        p_cdc_acm_obj = cdc_acm_obj;
    }
    CDC_ACM_EXIT_CRITICAL();

    // Everything OK: Start CDC-Driver task and return
    xTaskNotifyGive(driver_task_h);
    return ESP_OK;

client_err:
    usb_host_client_deregister(usb_client);
err: // Clean-up
    free(cdc_acm_obj);
    if (event_group) {
        vEventGroupDelete(event_group);
    }
    if (driver_task_h) {
        vTaskDelete(driver_task_h);
    }
    if (mutex) {
        vSemaphoreDelete(mutex);
    }
    return ret;
}

esp_err_t cdc_acm_host_uninstall()
{
    esp_err_t ret;

    CDC_ACM_ENTER_CRITICAL();
    CDC_ACM_CHECK_FROM_CRIT(p_cdc_acm_obj, ESP_ERR_INVALID_STATE);
    cdc_acm_obj_t *cdc_acm_obj = p_cdc_acm_obj; // Save Driver's handle to temporary handle
    CDC_ACM_EXIT_CRITICAL();

    xSemaphoreTake(p_cdc_acm_obj->open_close_mutex, portMAX_DELAY); // Wait for all open/close calls to finish

    CDC_ACM_ENTER_CRITICAL();
    if (SLIST_EMPTY(&p_cdc_acm_obj->cdc_devices_list)) { // Check that device list is empty (all devices closed)
        p_cdc_acm_obj = NULL; // NULL static driver pointer: No open/close calls form this point
    } else {
        ret = ESP_ERR_INVALID_STATE;
        CDC_ACM_EXIT_CRITICAL();
        goto unblock;
    }
    CDC_ACM_EXIT_CRITICAL();

    // Signal to CDC task to stop, unblock it and wait for its deletion
    xEventGroupSetBits(cdc_acm_obj->event_group, CDC_ACM_TEARDOWN);
    usb_host_client_unblock(cdc_acm_obj->cdc_acm_client_hdl);
    ESP_GOTO_ON_FALSE(
        xEventGroupWaitBits(cdc_acm_obj->event_group, CDC_ACM_TEARDOWN_COMPLETE, pdFALSE, pdFALSE, pdMS_TO_TICKS(100)),
        ESP_ERR_NOT_FINISHED, unblock, TAG,);

    // Free remaining resources and return
    vEventGroupDelete(cdc_acm_obj->event_group);
    xSemaphoreGive(cdc_acm_obj->open_close_mutex);
    vSemaphoreDelete(cdc_acm_obj->open_close_mutex);
    free(cdc_acm_obj);
    return ESP_OK;

unblock:
    xSemaphoreGive(cdc_acm_obj->open_close_mutex);
    return ret;
}

esp_err_t cdc_acm_host_register_new_dev_callback(cdc_acm_new_dev_callback_t new_dev_cb)
{
    CDC_ACM_ENTER_CRITICAL();
    p_cdc_acm_obj->new_dev_cb = new_dev_cb;
    CDC_ACM_EXIT_CRITICAL();
    return ESP_OK;
}

/**
 * @brief Free USB transfers used by this device
 *
 * @note There can be no transfers in flight, at the moment of calling this function.
 * @param[in] cdc_dev Pointer to CDC device
 */
static void cdc_acm_transfers_free(cdc_dev_t *cdc_dev)
{
    assert(cdc_dev);
    if (cdc_dev->notif.xfer != NULL) {
        usb_host_transfer_free(cdc_dev->notif.xfer);
        cdc_dev->notif.xfer = NULL;
    }
    if (cdc_dev->data.in_xfer != NULL) {
        cdc_acm_reset_in_transfer(cdc_dev);
        usb_host_transfer_free(cdc_dev->data.in_xfer);
        cdc_dev->data.in_xfer = NULL;
    }
    if (cdc_dev->data.out_xfer != NULL) {
        if (cdc_dev->data.out_xfer->context != NULL) {
            vSemaphoreDelete((SemaphoreHandle_t)cdc_dev->data.out_xfer->context);
            cdc_dev->data.out_xfer->context = NULL;
        }
        if (cdc_dev->data.out_mux != NULL) {
            vSemaphoreDelete(cdc_dev->data.out_mux);
            cdc_dev->data.out_mux = NULL;
        }
        usb_host_transfer_free(cdc_dev->data.out_xfer);
        cdc_dev->data.out_xfer = NULL;
    }
    if (cdc_dev->ctrl_transfer != NULL) {
        if (cdc_dev->ctrl_done != NULL) {
            vSemaphoreDelete(cdc_dev->ctrl_done);
            cdc_dev->ctrl_done = NULL;
        }
        usb_host_transfer_free(cdc_dev->ctrl_transfer);
        cdc_dev->ctrl_transfer = NULL;
    }
}

/**
 * @brief Allocate CDC transfers
 *
 * @param[in] cdc_dev       Pointer to CDC device
 * @param[in] notif_ep_desc Pointer to notification EP descriptor
 * @param[in] in_ep_desc-   Pointer to data IN EP descriptor
 * @param[in] in_buf_len    Length of data IN buffer
 * @param[in] out_ep_desc   Pointer to data OUT EP descriptor
 * @param[in] out_buf_len   Length of data OUT buffer
 * @return
 *     - ESP_OK:            Success
 *     - ESP_ERR_NO_MEM:    Not enough memory for transfers and semaphores allocation
 *     - ESP_ERR_NOT_FOUND: IN or OUT endpoints were not found in the selected interface
 */
static esp_err_t cdc_acm_transfers_allocate(cdc_dev_t *cdc_dev, const usb_ep_desc_t *notif_ep_desc, const usb_ep_desc_t *in_ep_desc, size_t in_buf_len, const usb_ep_desc_t *out_ep_desc, size_t out_buf_len)
{
    assert(in_ep_desc);
    assert(out_ep_desc);
    esp_err_t ret;

    // 1. Setup notification transfer if it is supported
    if (notif_ep_desc) {
        ESP_GOTO_ON_ERROR(
            usb_host_transfer_alloc(USB_EP_DESC_GET_MPS(notif_ep_desc), 0, &cdc_dev->notif.xfer),
            err, TAG,);
        cdc_dev->notif.xfer->device_handle = cdc_dev->dev_hdl;
        cdc_dev->notif.xfer->bEndpointAddress = notif_ep_desc->bEndpointAddress;
        cdc_dev->notif.xfer->callback = notif_xfer_cb;
        cdc_dev->notif.xfer->context = cdc_dev;
        cdc_dev->notif.xfer->num_bytes = USB_EP_DESC_GET_MPS(notif_ep_desc);
    }

    // 2. Setup control transfer
    ESP_GOTO_ON_ERROR(
        usb_host_transfer_alloc(CDC_ACM_CTRL_TRANSFER_SIZE, 0, &cdc_dev->ctrl_transfer),
        err, TAG,);
    cdc_dev->ctrl_transfer->timeout_ms = 1000;
    cdc_dev->ctrl_transfer->bEndpointAddress = 0;
    cdc_dev->ctrl_transfer->device_handle = cdc_dev->dev_hdl;
    cdc_dev->ctrl_transfer->callback = ctrl_xfer_cb;
    cdc_dev->ctrl_transfer->context = cdc_dev;
    cdc_dev->ctrl_done = xSemaphoreCreateBinary();
    ESP_GOTO_ON_FALSE(cdc_dev->ctrl_done, ESP_ERR_NO_MEM, err, TAG,);

    // 3. Setup IN data transfer (if it is required (in_buf_len > 0))
    if (in_buf_len != 0) {
        ESP_GOTO_ON_ERROR(
            usb_host_transfer_alloc(in_buf_len, 0, &cdc_dev->data.in_xfer),
            err, TAG,
        );
        assert(cdc_dev->data.in_xfer);
        cdc_dev->data.in_xfer->callback = in_xfer_cb;
        cdc_dev->data.in_xfer->num_bytes = in_buf_len;
        cdc_dev->data.in_xfer->bEndpointAddress = in_ep_desc->bEndpointAddress;
        cdc_dev->data.in_xfer->device_handle = cdc_dev->dev_hdl;
        cdc_dev->data.in_xfer->context = cdc_dev;
        cdc_dev->data.in_mps = USB_EP_DESC_GET_MPS(in_ep_desc);
        cdc_dev->data.in_data_buffer_base = cdc_dev->data.in_xfer->data_buffer;
    }

    // 4. Setup OUT bulk transfer (if it is required (out_buf_len > 0))
    if (out_buf_len != 0) {
        ESP_GOTO_ON_ERROR(
            usb_host_transfer_alloc(out_buf_len, 0, &cdc_dev->data.out_xfer),
            err, TAG,
        );
        assert(cdc_dev->data.out_xfer);
        cdc_dev->data.out_xfer->device_handle = cdc_dev->dev_hdl;
        cdc_dev->data.out_xfer->context = xSemaphoreCreateBinary();
        ESP_GOTO_ON_FALSE(cdc_dev->data.out_xfer->context, ESP_ERR_NO_MEM, err, TAG,);
        cdc_dev->data.out_mux = xSemaphoreCreateMutex();
        ESP_GOTO_ON_FALSE(cdc_dev->data.out_mux, ESP_ERR_NO_MEM, err, TAG,);
        cdc_dev->data.out_xfer->bEndpointAddress = out_ep_desc->bEndpointAddress;
        cdc_dev->data.out_xfer->callback = out_xfer_cb;
    }
    return ESP_OK;

err:
    cdc_acm_transfers_free(cdc_dev);
    return ret;
}

esp_err_t cdc_acm_host_open_v1_dispatch(uint16_t vid, uint16_t pid, uint8_t interface_idx,
                                        const cdc_acm_host_device_config_t *dev_config,
                                        cdc_acm_dev_hdl_t *cdc_hdl_ret)
{
    if (p_cdc_acm_obj == NULL || dev_config == NULL) {
        cdc_open_diag_context_t diag = cdc_open_diag_begin();
        const esp_err_t result = p_cdc_acm_obj == NULL ? ESP_ERR_INVALID_STATE : ESP_ERR_INVALID_ARG;
        cdc_open_diag_finish(&diag, result);
        return result;
    }
    const cdc_acm_host_open_config_t cfg = {
        .vid = vid,
        .pid = pid,
        .interface_idx = interface_idx,
        .dev_addr = CDC_HOST_ANY_DEV_ADDR,
        .connection_timeout_ms = dev_config->connection_timeout_ms,
        .out_buffer_size = dev_config->out_buffer_size,
        .in_buffer_size = dev_config->in_buffer_size,
        .event_cb = dev_config->event_cb,
        .data_cb = dev_config->data_cb,
        .user_arg = dev_config->user_arg,
    };
    return cdc_acm_host_open_v2(&cfg, cdc_hdl_ret);
}

esp_err_t cdc_acm_host_open_v2(const cdc_acm_host_open_config_t *open_config, cdc_acm_dev_hdl_t *cdc_hdl_ret)
{
    cdc_open_diag_context_t diag = cdc_open_diag_begin();
    esp_err_t ret = ESP_OK;
    if (p_cdc_acm_obj == NULL || open_config == NULL || cdc_hdl_ret == NULL) {
        ret = p_cdc_acm_obj == NULL ? ESP_ERR_INVALID_STATE : ESP_ERR_INVALID_ARG;
        cdc_open_diag_finish(&diag, ret);
        return ret;
    }

    xSemaphoreTake(p_cdc_acm_obj->open_close_mutex, portMAX_DELAY);
    if (p_cdc_acm_obj->failed_open != NULL) {
        diag.value.stage = CDC_ACM_HOST_OPEN_STAGE_CLEANUP_PENDING;
        ret = ESP_ERR_NOT_FINISHED;
        goto exit;
    }
    // Find underlying USB device
    cdc_dev_t *cdc_dev;
    ret = cdc_acm_find_and_open_usb_device(open_config->dev_addr, open_config->vid, open_config->pid,
                                           open_config->connection_timeout_ms, &cdc_dev, &diag);
    if (ESP_OK != ret) {
        goto exit;
    }

    // Get Device and Configuration descriptors
    const usb_config_desc_t *config_desc;
    const usb_device_desc_t *device_desc;
    diag.value.stage = CDC_ACM_HOST_OPEN_STAGE_DEVICE_DESCRIPTOR;
    ESP_GOTO_ON_ERROR(usb_host_get_device_descriptor(cdc_dev->dev_hdl, &device_desc),
                      err, TAG, "Could not read device descriptor");
    diag.value.stage = CDC_ACM_HOST_OPEN_STAGE_CONFIG_DESCRIPTOR;
    ESP_GOTO_ON_ERROR(usb_host_get_active_config_descriptor(cdc_dev->dev_hdl, &config_desc),
                      err, TAG, "Could not read active configuration descriptor");
    diag.value.config_length = config_desc->wTotalLength;

    // Parse the required interface descriptor
    cdc_parsed_info_t cdc_info;
    diag.value.stage = CDC_ACM_HOST_OPEN_STAGE_PARSE;
    ESP_GOTO_ON_ERROR(
        cdc_parse_interface_descriptor(device_desc, config_desc, open_config->interface_idx, &cdc_info),
        err, TAG, "Could not open required interface as CDC");

    // Save all members of cdc_dev
    cdc_dev->data.intf_desc = cdc_info.data_intf;
    cdc_dev->data_protocol = (cdc_data_protocol_t)cdc_dev->data.intf_desc->bInterfaceProtocol;
    cdc_dev->notif.intf_desc = cdc_info.notif_intf;
    if (cdc_info.notif_intf) {
        cdc_dev->comm_protocol = (cdc_comm_protocol_t)cdc_dev->notif.intf_desc->bInterfaceProtocol;
    }
    cdc_dev->cdc_func_desc = cdc_info.func;
    cdc_dev->cdc_func_desc_cnt = cdc_info.func_cnt;

    // For CDC compliant devices, this driver provides default implementation of CDC-ACM specific functions.
    if (cdc_dev->cdc_func_desc_cnt > 1) {
        cdc_dev->intf_func.line_coding_get = acm_compliant_line_coding_get;
        cdc_dev->intf_func.line_coding_set = acm_compliant_line_coding_set;
        cdc_dev->intf_func.set_control_line_state = acm_compliant_set_control_line_state;
        cdc_dev->intf_func.send_break = acm_compliant_send_break;
    }

    // The following line is here for backward compatibility with v1.0.*
    // where fixed size of IN buffer (equal to IN Maximum Packet Size) was used
    const size_t in_buf_size = (open_config->data_cb && (open_config->in_buffer_size == 0)) ? USB_EP_DESC_GET_MPS(cdc_info.in_ep) : open_config->in_buffer_size;

    // Allocate USB transfers, claim CDC interfaces and return CDC-ACM handle
    diag.value.stage = CDC_ACM_HOST_OPEN_STAGE_ALLOC_TRANSFERS;
    ESP_GOTO_ON_ERROR(
        cdc_acm_transfers_allocate(cdc_dev, cdc_info.notif_ep, cdc_info.in_ep, in_buf_size, cdc_info.out_ep, open_config->out_buffer_size),
        err, TAG,);
    ESP_GOTO_ON_ERROR(cdc_acm_start(cdc_dev, open_config->event_cb, open_config->data_cb, open_config->user_arg, &diag), err, TAG,);
    *cdc_hdl_ret = (cdc_acm_dev_hdl_t)cdc_dev;
    diag.value.stage = CDC_ACM_HOST_OPEN_STAGE_SUCCESS;
    cdc_open_diag_finish(&diag, ESP_OK);
    xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
    return ESP_OK;

err:
    if (cdc_dev->data_intf_claimed || cdc_dev->notif_intf_claimed) {
        /* No caller owns this failed handle. Keep one driver-owned quarantine
         * entry until the same close protocol used by live devices succeeds.
         * OUT was never published or submitted, so it needs no endpoint reset. */
        cdc_dev->data_out_stopped = true;
        CDC_ACM_ENTER_CRITICAL();
        p_cdc_acm_obj->failed_open = cdc_dev;
        p_cdc_acm_obj->failed_open_cleanup_result = ESP_OK;
        SLIST_INSERT_HEAD(&p_cdc_acm_obj->cdc_devices_list, cdc_dev, list_entry);
        CDC_ACM_EXIT_CRITICAL();
        ESP_LOGW(TAG, "Open failed at %s; USB resources retained for cleanup",
                 cdc_acm_host_open_stage_name(diag.value.stage));
        usb_host_client_unblock(p_cdc_acm_obj->cdc_acm_client_hdl);
    } else {
        cdc_acm_device_remove(cdc_dev);
    }
exit:
    cdc_open_diag_finish(&diag, ret);
    xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
    *cdc_hdl_ret = NULL;
    return ret;
}

static bool close_endpoint_already_gone(esp_err_t err, bool disconnected)
{
    return disconnected &&
           (err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_FOUND);
}

static esp_err_t stop_polling_endpoint(cdc_dev_t *cdc_dev,
                                       usb_transfer_t *transfer,
                                       bool *stopped)
{
    if (transfer == NULL || *stopped) {
        return ESP_OK;
    }
    const esp_err_t err =
        cdc_acm_reset_transfer_endpoint(cdc_dev->dev_hdl, transfer);
    if (err == ESP_OK || close_endpoint_already_gone(err, cdc_dev->disconnected)) {
        *stopped = true;
        return ESP_OK;
    }
    /* The host can still own an URB when close races a completion callback.
     * Preserve the object and retry after the client task has made progress. */
    return err == ESP_ERR_INVALID_STATE ? ESP_ERR_NOT_FINISHED : err;
}

static esp_err_t release_claimed_interface(cdc_dev_t *cdc_dev,
                                           const usb_intf_desc_t *intf_desc,
                                           bool *claimed)
{
    if (!*claimed || intf_desc == NULL) {
        return ESP_OK;
    }
    const esp_err_t err = usb_host_interface_release(
        p_cdc_acm_obj->cdc_acm_client_hdl, cdc_dev->dev_hdl,
        intf_desc->bInterfaceNumber);
    if (err == ESP_OK ||
        (cdc_dev->disconnected && err == ESP_ERR_NOT_FOUND)) {
        *claimed = false;
        return ESP_OK;
    }
    /* INVALID_STATE normally means an URB callback has not settled yet. Keep
     * the object and let the application retry close after the host task runs. */
    return err == ESP_ERR_INVALID_STATE ? ESP_ERR_NOT_FINISHED : err;
}

/* The caller owns open_close_mutex and has found this device in the list. */
static esp_err_t cdc_acm_close_device_locked(cdc_dev_t *cdc_dev)
{
    CDC_ACM_ENTER_CRITICAL();
    // No user callbacks or new transfers from this point.
    cdc_dev->closing = true;
    cdc_dev->notif.cb = NULL;
    cdc_dev->data.in_cb = NULL;
    const bool ctrl_busy = cdc_dev->ctrl_in_flight ||
        (cdc_dev->ctrl_needs_retire &&
         cdc_dev->ctrl_completion_epoch == cdc_lib_events_epoch);
    CDC_ACM_EXIT_CRITICAL();

    if (ctrl_busy) {
        /* EP0 is owned by USBH, not the CDC data interface. Neither releasing
         * BULK endpoints nor a wait timeout proves control ownership ended. */
        return ESP_ERR_NOT_FINISHED;
    }

    esp_err_t ret = stop_polling_endpoint(cdc_dev, cdc_dev->data.in_xfer,
                                          &cdc_dev->data_in_stopped);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = stop_polling_endpoint(cdc_dev, cdc_dev->data.out_xfer,
                                &cdc_dev->data_out_stopped);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = stop_polling_endpoint(cdc_dev, cdc_dev->notif.xfer,
                                &cdc_dev->notif_stopped);
    if (ret != ESP_OK) {
        return ret;
    }

    /* Release the optional notification interface first. Each successful
     * release is remembered so a partial close can be retried safely. */
    ret = release_claimed_interface(cdc_dev, cdc_dev->notif.intf_desc,
                                    &cdc_dev->notif_intf_claimed);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = release_claimed_interface(cdc_dev, cdc_dev->data.intf_desc,
                                    &cdc_dev->data_intf_claimed);
    if (ret != ESP_OK) {
        return ret;
    }

    CDC_ACM_ENTER_CRITICAL();
    SLIST_REMOVE(&p_cdc_acm_obj->cdc_devices_list, cdc_dev, cdc_dev_s, list_entry);
    if (p_cdc_acm_obj->failed_open == cdc_dev) {
        p_cdc_acm_obj->failed_open = NULL;
    }
    CDC_ACM_EXIT_CRITICAL();

    cdc_acm_device_remove(cdc_dev);
    return ESP_OK;
}

esp_err_t cdc_acm_host_close(cdc_acm_dev_hdl_t cdc_hdl)
{
    CDC_ACM_CHECK(p_cdc_acm_obj, ESP_ERR_INVALID_STATE);
    CDC_ACM_CHECK(cdc_hdl, ESP_ERR_INVALID_ARG);

    /* An active control/write owns this object. Let the worker retry rather
     * than block close behind the control request's five-second deadline. */
    if (xSemaphoreTake(p_cdc_acm_obj->open_close_mutex, 0) != pdTRUE) {
        return ESP_ERR_NOT_FINISHED;
    }
    cdc_dev_t *cdc_dev;
    CDC_ACM_ENTER_CRITICAL();
    SLIST_FOREACH(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry) {
        if (cdc_dev == (cdc_dev_t *)cdc_hdl) break;
    }
    CDC_ACM_EXIT_CRITICAL();
    // A stale handle is only compared, never dereferenced.
    const esp_err_t ret = cdc_dev != NULL ?
        cdc_acm_close_device_locked(cdc_dev) : ESP_OK;
    xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
    return ret;
}

static void cdc_acm_reap_failed_open(cdc_acm_obj_t *cdc_acm_obj)
{
    /* Retain the quarantine pointer under the same mutex as open/close/free.
     * Contention costs no client-task wait; the next 20 ms pass retries. */
    if (xSemaphoreTake(cdc_acm_obj->open_close_mutex, 0) != pdTRUE) return;
    cdc_dev_t *failed_open = cdc_acm_obj->failed_open;
    if (failed_open == NULL) {
        xSemaphoreGive(cdc_acm_obj->open_close_mutex);
        return;
    }

    /* This runs only after the client event pass. IDF interface release proves
     * the endpoint's URBs and callbacks have retired before any storage frees. */
    const esp_err_t result = cdc_acm_close_device_locked(failed_open);
    const bool changed = result != ESP_OK &&
        cdc_acm_obj->failed_open_cleanup_result != result;
    if (changed) cdc_acm_obj->failed_open_cleanup_result = result;
    xSemaphoreGive(cdc_acm_obj->open_close_mutex);
    if (result == ESP_OK) {
        ESP_LOGD(TAG, "Failed open cleanup complete");
        return;
    }
    if (changed) ESP_LOGW(TAG, "Failed open cleanup pending: %s", esp_err_to_name(result));
}

void cdc_acm_host_desc_print(cdc_acm_dev_hdl_t cdc_hdl)
{
    assert(cdc_hdl);
    cdc_dev_t *cdc_dev = (cdc_dev_t *)cdc_hdl;

    const usb_device_desc_t *device_desc;
    const usb_config_desc_t *config_desc;
    ESP_ERROR_CHECK_WITHOUT_ABORT(usb_host_get_device_descriptor(cdc_dev->dev_hdl, &device_desc));
    ESP_ERROR_CHECK_WITHOUT_ABORT(usb_host_get_active_config_descriptor(cdc_dev->dev_hdl, &config_desc));
    usb_print_device_descriptor(device_desc);
    usb_print_config_descriptor(config_desc, cdc_print_desc);
}

/**
 * @brief Check finished transfer status
 *
 * Return to on transfer completed OK.
 * Cancel the transfer and issue user's callback in case of an error.
 *
 * @param[in] transfer Transfer to be checked
 * @return true Transfer completed
 * @return false Transfer NOT completed
 */
static bool cdc_acm_is_transfer_completed(usb_transfer_t *transfer)
{
    cdc_dev_t *cdc_dev = (cdc_dev_t *)transfer->context;
    bool completed = false;

    switch (transfer->status) {
    case USB_TRANSFER_STATUS_COMPLETED:
        completed = true;
        break;
    case USB_TRANSFER_STATUS_NO_DEVICE: // User is notified about device disconnection from usb_event_cb
    case USB_TRANSFER_STATUS_CANCELED:
        break;
    case USB_TRANSFER_STATUS_ERROR:
    case USB_TRANSFER_STATUS_TIMED_OUT:
    case USB_TRANSFER_STATUS_STALL:
    case USB_TRANSFER_STATUS_OVERFLOW:
    case USB_TRANSFER_STATUS_SKIPPED:
    default:
        // Transfer was not completed or cancelled by user. Inform user about this
        if (cdc_dev->notif.cb) {
            const cdc_acm_host_dev_event_data_t error_event = {
                .type = CDC_ACM_HOST_ERROR,
                .data.error = (int) transfer->status
            };
            cdc_dev->notif.cb(&error_event, cdc_dev->cb_arg);
        }
    }
    return completed;
}

static void in_xfer_cb(usb_transfer_t *transfer)
{
    ESP_LOGD(TAG, "in xfer cb");
    cdc_dev_t *cdc_dev = (cdc_dev_t *)transfer->context;

    if (!cdc_acm_is_transfer_completed(transfer)) {
        return;
    }

    if (cdc_dev->data.in_cb) {
        const bool data_processed = cdc_dev->data.in_cb(transfer->data_buffer, transfer->actual_num_bytes, cdc_dev->cb_arg);

        // Information for developers:
        // In order to save RAM and CPU time, the application can indicate that the received data was not processed and that the application expects more data.
        // In this case, the next received data must be appended to the existing buffer.
        // Since the data_buffer in usb_transfer_t is a constant pointer, we must cast away to const qualifier.
        if (!data_processed) {
#if !SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
            // In case the received data was not processed, the next RX data must be appended to current buffer
            uint8_t **ptr = (uint8_t **)(&(transfer->data_buffer));
            *ptr += transfer->actual_num_bytes;

            // Calculate remaining space in the buffer. Attention: pointer arithmetic!
            size_t space_left = transfer->data_buffer_size - (transfer->data_buffer - cdc_dev->data.in_data_buffer_base);
            uint16_t mps = cdc_dev->data.in_mps;
            transfer->num_bytes = (space_left / mps) * mps; // Round down to MPS for next transfer

            if (transfer->num_bytes == 0) {
                // The IN buffer cannot accept more data, inform the user and reset the buffer
                ESP_LOGW(TAG, "IN buffer overflow");
                cdc_dev->serial_state.bOverRun = true;
                if (cdc_dev->notif.cb) {
                    const cdc_acm_host_dev_event_data_t serial_state_event = {
                        .type = CDC_ACM_HOST_SERIAL_STATE,
                        .data.serial_state = cdc_dev->serial_state
                    };
                    cdc_dev->notif.cb(&serial_state_event, cdc_dev->cb_arg);
                }

                cdc_acm_reset_in_transfer(cdc_dev);
                cdc_dev->serial_state.bOverRun = false;
            }
#else
            // For targets that must sync internal memory through L1CACHE, we cannot change the data_buffer
            // because it would lead to unaligned cache sync, which is not allowed
            ESP_LOGW(TAG, "RX buffer append is not supported on this target!");
#endif
        } else {
            cdc_acm_reset_in_transfer(cdc_dev);
        }
    }

    CDC_ACM_ENTER_CRITICAL();
    const bool keep_polling = !cdc_dev->closing && !cdc_dev->disconnected;
    CDC_ACM_EXIT_CRITICAL();
    if (keep_polling) {
        ESP_LOGD(TAG, "Submitting poll for BULK IN transfer");
        const esp_err_t result = usb_host_transfer_submit(cdc_dev->data.in_xfer);
        if (result != ESP_OK) {
            /* A rejected submission has no completion callback. Report it so
             * the owner can recover on its worker instead of silently losing
             * all further RX. A close/DEV_GONE racing the submit already owns
             * recovery; do not turn that expected shutdown into a new fault. */
            CDC_ACM_ENTER_CRITICAL();
            cdc_acm_host_dev_callback_t event_cb =
                (!cdc_dev->closing && !cdc_dev->disconnected) ? cdc_dev->notif.cb : NULL;
            void *cb_arg = cdc_dev->cb_arg;
            CDC_ACM_EXIT_CRITICAL();
            if (event_cb != NULL) {
                const cdc_acm_host_dev_event_data_t event = {
                    .type = CDC_ACM_HOST_TRANSFER_SUBMIT_ERROR,
                    .data.submit_error = {
                        .error = result,
                        .endpoint = transfer->bEndpointAddress,
                    },
                };
                /* Do not hold the driver lock or touch the device after the
                 * user callback. Never retry or close from the RX callback. */
                event_cb(&event, cb_arg);
            }
        }
    }
}

static void notif_xfer_cb(usb_transfer_t *transfer)
{
    ESP_LOGD(TAG, "notif xfer cb");
    cdc_dev_t *cdc_dev = (cdc_dev_t *)transfer->context;

    if (cdc_acm_is_transfer_completed(transfer)) {
        cdc_notification_t *notif = (cdc_notification_t *)transfer->data_buffer;
        switch (notif->bNotificationCode) {
        case USB_CDC_NOTIF_NETWORK_CONNECTION: {
            if (cdc_dev->notif.cb) {
                const cdc_acm_host_dev_event_data_t net_conn_event = {
                    .type = CDC_ACM_HOST_NETWORK_CONNECTION,
                    .data.network_connected = (bool) notif->wValue
                };
                cdc_dev->notif.cb(&net_conn_event, cdc_dev->cb_arg);
            }
            break;
        }
        case USB_CDC_NOTIF_SERIAL_STATE: {
            cdc_dev->serial_state.val = *((uint16_t *)notif->Data);
            if (cdc_dev->notif.cb) {
                const cdc_acm_host_dev_event_data_t serial_state_event = {
                    .type = CDC_ACM_HOST_SERIAL_STATE,
                    .data.serial_state = cdc_dev->serial_state
                };
                cdc_dev->notif.cb(&serial_state_event, cdc_dev->cb_arg);
            }
            break;
        }
        case USB_CDC_NOTIF_RESPONSE_AVAILABLE: // Encapsulated commands not implemented - fallthrough
        default:
            ESP_LOGW(TAG, "Unsupported notification type 0x%02X", notif->bNotificationCode);
            ESP_LOG_BUFFER_HEX(TAG, transfer->data_buffer, transfer->actual_num_bytes);
            break;
        }

        CDC_ACM_ENTER_CRITICAL();
        const bool keep_polling = !cdc_dev->closing && !cdc_dev->disconnected;
        CDC_ACM_EXIT_CRITICAL();
        if (keep_polling) {
            // Start polling for new data again
            ESP_LOGD(TAG, "Submitting poll for INTR IN transfer");
            usb_host_transfer_submit(cdc_dev->notif.xfer);
        }
    }
}

static void out_xfer_cb(usb_transfer_t *transfer)
{
    ESP_LOGD(TAG, "out/ctrl xfer cb");
    assert(transfer->context);
    xSemaphoreGive((SemaphoreHandle_t)transfer->context);
}

static void ctrl_xfer_cb(usb_transfer_t *transfer)
{
    cdc_dev_t *cdc_dev = transfer->context;
    /* Keep in_flight set while signaling: the waiting caller can run on the
     * other core and attempt close before this callback finishes. */
    xSemaphoreGive(cdc_dev->ctrl_done);
    CDC_ACM_ENTER_CRITICAL();
    cdc_dev->ctrl_completion_epoch = cdc_lib_events_epoch;
    cdc_dev->ctrl_needs_retire = true;
    cdc_dev->ctrl_in_flight = false;
    CDC_ACM_EXIT_CRITICAL();
    /* No access to the device/transfer after publishing callback completion. */
}

/**
 * @brief Resume CDC device
 *
 * Submit poll for BULK IN and INTR IN transfers
 *
 * @param cdc_dev
 * @return esp_err_t
 */
#ifdef CDC_HOST_SUSPEND_RESUME_API_SUPPORTED
static esp_err_t cdc_acm_resume(cdc_dev_t *cdc_dev)
{
    assert(cdc_dev);
    CDC_ACM_ENTER_CRITICAL();
    const bool usable = !cdc_dev->closing && !cdc_dev->disconnected;
    CDC_ACM_EXIT_CRITICAL();
    if (!usable) return ESP_ERR_INVALID_STATE;
    if (cdc_dev->data.in_xfer) {
        ESP_LOGD(TAG, "Submitting poll for BULK IN transfer");
        ESP_RETURN_ON_ERROR(usb_host_transfer_submit(cdc_dev->data.in_xfer),
                            TAG, "Could not resume BULK IN transfer");
    }

    if (cdc_dev->notif.xfer) {
        ESP_LOGD(TAG, "Submitting poll for INTR IN transfer");
        ESP_RETURN_ON_ERROR(usb_host_transfer_submit(cdc_dev->notif.xfer),
                            TAG, "Could not resume INTR IN transfer");
    }
    return ESP_OK;
}
#endif // CDC_HOST_SUSPEND_RESUME_API_SUPPORTED

static void usb_event_cb(const usb_host_client_event_msg_t *event_msg, void *arg)
{
    switch (event_msg->event) {
    case USB_HOST_CLIENT_EVENT_NEW_DEV: {
        // Guard p_cdc_acm_obj->new_dev_cb from concurrent access
        ESP_LOGD(TAG, "New device connected");
        CDC_ACM_ENTER_CRITICAL();
        cdc_acm_new_dev_callback_t _new_dev_cb = p_cdc_acm_obj->new_dev_cb;
        CDC_ACM_EXIT_CRITICAL();

        esp_err_t open_result = ESP_ERR_NOT_SUPPORTED;
        esp_err_t close_result = ESP_ERR_NOT_SUPPORTED;
        if (_new_dev_cb) {
            usb_device_handle_t new_dev;
            open_result = usb_host_device_open(p_cdc_acm_obj->cdc_acm_client_hdl, event_msg->new_dev.address, &new_dev);
            if (open_result == ESP_OK) {
                assert(new_dev);
                _new_dev_cb(new_dev);
                close_result = usb_host_device_close(p_cdc_acm_obj->cdc_acm_client_hdl, new_dev);
            }
        }
        const uint32_t event_ms = pdTICKS_TO_MS(xTaskGetTickCount());
        portENTER_CRITICAL(&cdc_diag_lock);
        cdc_event_diagnostics.new_dev_count++;
        cdc_event_diagnostics.new_dev_address = event_msg->new_dev.address;
        cdc_event_diagnostics.new_dev_ms = event_ms;
        cdc_event_diagnostics.new_dev_open_result = open_result;
        cdc_event_diagnostics.new_dev_close_result = close_result;
        portEXIT_CRITICAL(&cdc_diag_lock);
        break;
    }
    case USB_HOST_CLIENT_EVENT_DEV_GONE: {
        ESP_LOGD(TAG, "Device suddenly disconnected");
        const uint32_t event_ms = pdTICKS_TO_MS(xTaskGetTickCount());
        portENTER_CRITICAL(&cdc_diag_lock);
        cdc_event_diagnostics.gone_count++;
        cdc_event_diagnostics.gone_ms = event_ms;
        portEXIT_CRITICAL(&cdc_diag_lock);
        // Find CDC pseudo-devices associated with this USB device and close them
        cdc_dev_t *cdc_dev;
        cdc_dev_t *tcdc_dev;
        // We are using 'SAFE' version of 'SLIST_FOREACH' which enables user to close the disconnected device in the callback
        SLIST_FOREACH_SAFE(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry, tcdc_dev) {
            if (cdc_dev->dev_hdl == event_msg->dev_gone.dev_hdl) {
                CDC_ACM_ENTER_CRITICAL();
                cdc_dev->disconnected = true;
                cdc_acm_host_dev_callback_t event_cb = cdc_dev->notif.cb;
                CDC_ACM_EXIT_CRITICAL();
                if (event_cb == NULL) {
                    continue;
                }
                // The suddenly disconnected device was opened by this driver: inform user about this
                const cdc_acm_host_dev_event_data_t disconn_event = {
                    .type = CDC_ACM_HOST_DEVICE_DISCONNECTED,
                    .data.cdc_hdl = (cdc_acm_dev_hdl_t) cdc_dev,
                };
                event_cb(&disconn_event, cdc_dev->cb_arg);
            }
        }
        break;
    }
#ifdef CDC_HOST_SUSPEND_RESUME_API_SUPPORTED
    case USB_HOST_CLIENT_EVENT_DEV_SUSPENDED: {
        ESP_LOGD(TAG, "Device suspended");
        // Find CDC pseudo-devices associated with this USB device and deliver suspend event to the user
        cdc_dev_t *cdc_dev;
        cdc_dev_t *tcdc_dev;
        SLIST_FOREACH_SAFE(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry, tcdc_dev) {
            if (cdc_dev->dev_hdl == event_msg->dev_suspend_resume.dev_hdl && cdc_dev->notif.cb) {

                // The driver does not have to do anything to suspend the device,
                // the usb host lib already halted and flushed all EPs

                // The suspended device was opened by this driver: inform user about this
                const cdc_acm_host_dev_event_data_t suspend_event = {
                    .type = CDC_ACM_HOST_DEVICE_SUSPENDED,
                    .data.cdc_hdl = (cdc_acm_dev_hdl_t) cdc_dev,
                };
                cdc_dev->notif.cb(&suspend_event, cdc_dev->cb_arg);
            }
        }
        break;
    }
    case USB_HOST_CLIENT_EVENT_DEV_RESUMED: {
        ESP_LOGD(TAG, "Device resumed");
        // Find CDC pseudo-devices associated with this USB device and deliver resume event to the user
        cdc_dev_t *cdc_dev;
        cdc_dev_t *tcdc_dev;
        esp_err_t event_result = ESP_ERR_NOT_FOUND;
        SLIST_FOREACH_SAFE(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry, tcdc_dev) {
            if (cdc_dev->dev_hdl == event_msg->dev_suspend_resume.dev_hdl) {

                // Resume the pseudo-device
                const esp_err_t resume_result = cdc_acm_resume(cdc_dev);
                event_result = resume_result;
                if (resume_result != ESP_OK) {
                    ESP_LOGW(TAG, "CDC device resume incomplete: %s",
                             esp_err_to_name(resume_result));
                    break;
                }

                if (cdc_dev->notif.cb != NULL) {
                    // The resumed device was opened by this driver: inform user about this
                    const cdc_acm_host_dev_event_data_t resume_event = {
                        .type = CDC_ACM_HOST_DEVICE_RESUMED,
                        .data.cdc_hdl = (cdc_acm_dev_hdl_t) cdc_dev,
                    };
                    cdc_dev->notif.cb(&resume_event, cdc_dev->cb_arg);
                }
            }
        }
        const uint32_t event_ms = pdTICKS_TO_MS(xTaskGetTickCount());
        portENTER_CRITICAL(&cdc_diag_lock);
        cdc_event_diagnostics.resume_count++;
        cdc_event_diagnostics.resume_ms = event_ms;
        cdc_event_diagnostics.resume_result = event_result;
        portEXIT_CRITICAL(&cdc_diag_lock);
        break;
    }
#endif // CDC_HOST_SUSPEND_RESUME_API_SUPPORTED
    default:
        ESP_LOGE(TAG, "Unrecognized USB Host client event");
        break;
    }
}

esp_err_t cdc_acm_host_data_tx_blocking(cdc_acm_dev_hdl_t cdc_hdl, const uint8_t *data, size_t data_len, uint32_t timeout_ms)
{
    esp_err_t ret = ESP_OK;
    CDC_ACM_CHECK(p_cdc_acm_obj, ESP_ERR_INVALID_STATE);
    CDC_ACM_CHECK(cdc_hdl, ESP_ERR_INVALID_ARG);
    CDC_ACM_CHECK(data && (data_len > 0), ESP_ERR_INVALID_ARG);

    // Record start time for timeout tracking
    TickType_t start_ticks = xTaskGetTickCount();
    TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);
    TickType_t elapsed_ticks = 0;
    int remaining_timeout_ticks = timeout_ticks;

    /* Keep the device object alive for the whole blocking transfer. Close uses
     * the same mutex and can only free it after this function returns. */
    if (xSemaphoreTake(p_cdc_acm_obj->open_close_mutex,
                       remaining_timeout_ticks) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    cdc_dev_t *cdc_dev = NULL;
    bool usable = false;
    CDC_ACM_ENTER_CRITICAL();
    SLIST_FOREACH(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry) {
        if (cdc_dev == (cdc_dev_t *)cdc_hdl) {
            usable = !cdc_dev->closing && !cdc_dev->disconnected && !cdc_dev->out_faulted;
            break;
        }
    }
    CDC_ACM_EXIT_CRITICAL();
    if (cdc_dev == NULL || !usable) {
        ret = ESP_ERR_INVALID_STATE;
        goto release_driver;
    }
    if (cdc_dev->data.out_xfer == NULL) {
        ret = ESP_ERR_NOT_SUPPORTED;
        goto release_driver;
    }

    elapsed_ticks = xTaskGetTickCount() - start_ticks;
    remaining_timeout_ticks = timeout_ticks - elapsed_ticks;
    if (remaining_timeout_ticks <= 0) {
        ret = ESP_ERR_TIMEOUT;
        goto release_driver;
    }

    const size_t buffer_size = cdc_dev->data.out_xfer->data_buffer_size;
    const uint8_t *data_ptr = data;
    size_t remaining = data_len;

    // Take OUT mutex for the entire transfer operation
    BaseType_t taken = xSemaphoreTake(cdc_dev->data.out_mux, remaining_timeout_ticks);
    if (taken != pdTRUE) {
        ret = ESP_ERR_TIMEOUT;
        goto release_driver;
    }

    SemaphoreHandle_t transfer_finished_semaphore = (SemaphoreHandle_t)cdc_dev->data.out_xfer->context;

    // Process data in chunks if it's larger than the buffer size
    while (remaining > 0) {
        /* Include OUT mutex contention and every previous chunk in the same
         * caller budget. Never submit new bytes after that budget expired. */
        elapsed_ticks = xTaskGetTickCount() - start_ticks;
        if (elapsed_ticks >= timeout_ticks) {
            ret = ESP_ERR_TIMEOUT;
            goto unblock;
        }
        remaining_timeout_ticks = timeout_ticks - elapsed_ticks;
        size_t chunk_size = (remaining > buffer_size) ? buffer_size : remaining;

        ESP_LOGV(TAG, "Submitting BULK OUT transfer chunk: %zu bytes (remaining: %zu)", chunk_size, remaining);
        xSemaphoreTake(transfer_finished_semaphore, 0); // Make sure the semaphore is taken before we submit new transfer

        memcpy(cdc_dev->data.out_xfer->data_buffer, data_ptr, chunk_size);
        cdc_dev->data.out_xfer->num_bytes = chunk_size;
        // Use remaining timeout for this chunk's transfer timeout
        cdc_dev->data.out_xfer->timeout_ms = pdTICKS_TO_MS(remaining_timeout_ticks);
        ESP_GOTO_ON_ERROR(usb_host_transfer_submit(cdc_dev->data.out_xfer), unblock, TAG,);

        // Wait for OUT transfer completion with remaining timeout
        taken = xSemaphoreTake(transfer_finished_semaphore, remaining_timeout_ticks);
        elapsed_ticks = xTaskGetTickCount() - start_ticks;
        remaining_timeout_ticks = timeout_ticks - elapsed_ticks;
        if (!taken || remaining_timeout_ticks < 0) {
            cdc_dev->out_faulted = true;
            cdc_acm_reset_transfer_endpoint(cdc_dev->dev_hdl, cdc_dev->data.out_xfer); // Resetting the endpoint will cause all in-progress transfers to complete
            ESP_LOGW(TAG, "TX transfer timeout");
            ret = ESP_ERR_TIMEOUT;
            goto unblock;
        }

        ESP_GOTO_ON_FALSE(cdc_dev->data.out_xfer->status == USB_TRANSFER_STATUS_COMPLETED, ESP_ERR_INVALID_RESPONSE, unblock, TAG, "Bulk OUT transfer error");
        ESP_GOTO_ON_FALSE(cdc_dev->data.out_xfer->actual_num_bytes == chunk_size, ESP_ERR_INVALID_RESPONSE, unblock, TAG, "Incorrect number of bytes transferred");

        remaining -= chunk_size;
        data_ptr += chunk_size;
    }

    ret = ESP_OK;

unblock:
    /* A completion can arrive after cancellation. Reusing the transfer here
     * lets that old callback complete a newer request or overwrite its buffer.
     * Only close/reopen establishes a fresh transfer and semaphore. */
    if (ret != ESP_OK) cdc_dev->out_faulted = true;
    xSemaphoreGive(cdc_dev->data.out_mux);
release_driver:
    xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
    return ret;
}

/* Retain a live device under the same mutex used by close, before dereferencing
 * a caller's handle. One deadline includes contention and USB completion. */
static esp_err_t control_lock(cdc_acm_dev_hdl_t handle, TickType_t start,
                              cdc_dev_t **device)
{
    CDC_ACM_CHECK(p_cdc_acm_obj, ESP_ERR_INVALID_STATE);
    CDC_ACM_CHECK(handle, ESP_ERR_INVALID_ARG);
    const TickType_t budget = pdMS_TO_TICKS(CDC_ACM_CTRL_TIMEOUT_MS);
    const TickType_t elapsed = xTaskGetTickCount() - start;
    if (elapsed >= budget || xSemaphoreTake(p_cdc_acm_obj->open_close_mutex,
                                            budget - elapsed) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    cdc_dev_t *found = NULL;
    CDC_ACM_ENTER_CRITICAL();
    SLIST_FOREACH(found, &p_cdc_acm_obj->cdc_devices_list, list_entry) {
        if (found == (cdc_dev_t *)handle) break;
    }
    const bool usable = found != NULL && !found->closing &&
        !found->disconnected && !found->ctrl_faulted && !found->ctrl_in_flight;
    CDC_ACM_EXIT_CRITICAL();
    if (!usable) {
        xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
        return ESP_ERR_INVALID_STATE;
    }
    *device = found;
    return ESP_OK;
}

/* Caller holds open_close_mutex. A successful submit owns the transfer until
 * ctrl_xfer_cb publishes completion, even after the blocking wait times out. */
static esp_err_t control_transfer_locked(cdc_dev_t *cdc_dev, TickType_t start,
                                         uint8_t bmRequestType, uint8_t bRequest,
                                         uint16_t wValue, uint16_t wIndex,
                                         uint16_t wLength, uint8_t *data)
{
    CDC_ACM_CHECK(wLength == 0 || data != NULL, ESP_ERR_INVALID_ARG);
    CDC_ACM_CHECK(cdc_dev->ctrl_transfer->data_buffer_size >=
                  wLength + sizeof(usb_setup_packet_t), ESP_ERR_INVALID_SIZE);
    const TickType_t budget = pdMS_TO_TICKS(CDC_ACM_CTRL_TIMEOUT_MS);
    TickType_t elapsed = xTaskGetTickCount() - start;
    if (elapsed >= budget) return ESP_ERR_TIMEOUT;

    usb_setup_packet_t *req = (usb_setup_packet_t *)cdc_dev->ctrl_transfer->data_buffer;
    uint8_t *start_of_data = (uint8_t *)req + sizeof(*req);
    *req = (usb_setup_packet_t){ .bmRequestType = bmRequestType,
        .bRequest = bRequest, .wValue = wValue, .wIndex = wIndex, .wLength = wLength };
    const bool in_transfer = bmRequestType & USB_BM_REQUEST_TYPE_DIR_IN;
    if (!in_transfer && wLength != 0) memcpy(start_of_data, data, wLength);
    cdc_dev->ctrl_transfer->num_bytes = wLength + sizeof(*req);
    (void)xSemaphoreTake(cdc_dev->ctrl_done, 0);
    CDC_ACM_ENTER_CRITICAL();
    cdc_dev->ctrl_in_flight = true;
    CDC_ACM_EXIT_CRITICAL();
    esp_err_t ret = usb_host_transfer_submit_control(
        p_cdc_acm_obj->cdc_acm_client_hdl, cdc_dev->ctrl_transfer);
    if (ret != ESP_OK) {
        CDC_ACM_ENTER_CRITICAL();
        cdc_dev->ctrl_in_flight = false; /* submission did not acquire ownership */
        cdc_dev->ctrl_faulted = true;
        CDC_ACM_EXIT_CRITICAL();
        return ret;
    }
    elapsed = xTaskGetTickCount() - start;
    if (elapsed >= budget ||
        xSemaphoreTake(cdc_dev->ctrl_done, budget - elapsed) != pdTRUE) {
        /* IDF 5.5 does not implement usb_transfer_t.timeout_ms. Do not assume
         * EP0 was canceled or free/reuse its storage after this wait expires. */
        ret = ESP_ERR_TIMEOUT;
    } else if (cdc_dev->ctrl_transfer->status != USB_TRANSFER_STATUS_COMPLETED ||
               cdc_dev->ctrl_transfer->actual_num_bytes != cdc_dev->ctrl_transfer->num_bytes) {
        ret = ESP_ERR_INVALID_RESPONSE;
    } else if (in_transfer && wLength != 0) {
        memcpy(data, start_of_data, wLength);
    }
    if (ret != ESP_OK) {
        CDC_ACM_ENTER_CRITICAL();
        cdc_dev->ctrl_faulted = true;
        CDC_ACM_EXIT_CRITICAL();
    }
    return ret;
}

esp_err_t cdc_acm_host_send_custom_request(cdc_acm_dev_hdl_t cdc_hdl, uint8_t bmRequestType, uint8_t bRequest, uint16_t wValue, uint16_t wIndex, uint16_t wLength, uint8_t *data)
{
    const TickType_t start = xTaskGetTickCount();
    cdc_dev_t *device;
    esp_err_t ret = control_lock(cdc_hdl, start, &device);
    if (ret != ESP_OK) return ret;
    ret = control_transfer_locked(device, start, bmRequestType, bRequest,
                                  wValue, wIndex, wLength, data);
    xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
    return ret;
}

esp_err_t cdc_acm_host_protocols_get(cdc_acm_dev_hdl_t cdc_hdl, cdc_comm_protocol_t *comm, cdc_data_protocol_t *data)
{
    CDC_ACM_CHECK(cdc_hdl, ESP_ERR_INVALID_ARG);
    cdc_dev_t *cdc_dev = (cdc_dev_t *)cdc_hdl;

    if (comm != NULL) {
        *comm = cdc_dev->comm_protocol;
    }
    if (data != NULL) {
        *data = cdc_dev->data_protocol;
    }
    return ESP_OK;
}

esp_err_t cdc_acm_host_cdc_desc_get(cdc_acm_dev_hdl_t cdc_hdl, cdc_desc_subtype_t desc_type, const usb_standard_desc_t **desc_out)
{
    CDC_ACM_CHECK(cdc_hdl, ESP_ERR_INVALID_ARG);
    CDC_ACM_CHECK(desc_type < USB_CDC_DESC_SUBTYPE_MAX, ESP_ERR_INVALID_ARG);
    cdc_dev_t *cdc_dev = (cdc_dev_t *)cdc_hdl;
    esp_err_t ret = ESP_ERR_NOT_FOUND;
    *desc_out = NULL;

    for (int i = 0; i < cdc_dev->cdc_func_desc_cnt; i++) {
        const cdc_header_desc_t *_desc = (const cdc_header_desc_t *)((*(cdc_dev->cdc_func_desc))[i]);
        if (_desc->bDescriptorSubtype == desc_type) {
            ret = ESP_OK;
            *desc_out = (const usb_standard_desc_t *)_desc;
            break;
        }
    }
    return ret;
}

#ifdef CDC_HOST_REMOTE_WAKE_SUPPORTED

esp_err_t cdc_acm_host_enable_remote_wakeup(cdc_acm_dev_hdl_t cdc_hdl, bool enable)
{
    const TickType_t start = xTaskGetTickCount();
    cdc_dev_t *this_cdc_dev;
    esp_err_t ret = control_lock(cdc_hdl, start, &this_cdc_dev);
    if (ret != ESP_OK) return ret;

    const usb_config_desc_t *config_desc;
    ret = usb_host_get_active_config_descriptor(this_cdc_dev->dev_hdl, &config_desc);
    if (ret != ESP_OK) goto release_driver;
    if (!(config_desc->bmAttributes & USB_BM_ATTRIBUTES_WAKEUP)) {
        ret = ESP_ERR_NOT_SUPPORTED;
        goto release_driver;
    }
    bool remote_wake_enabled = false;
    cdc_dev_t *cdc_dev;
    CDC_ACM_ENTER_CRITICAL();
    SLIST_FOREACH(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry) {
        if (cdc_dev->dev_hdl == this_cdc_dev->dev_hdl && cdc_dev->remote_wakeup_enabled) {
            remote_wake_enabled = true;
            break;
        }
    }
    CDC_ACM_EXIT_CRITICAL();
    if (remote_wake_enabled == enable) goto release_driver;

    usb_setup_packet_t req;
    if (enable) USB_SETUP_PACKET_INIT_SET_FEATURE(&req, DEVICE_REMOTE_WAKEUP);
    else USB_SETUP_PACKET_INIT_CLEAR_FEATURE(&req, DEVICE_REMOTE_WAKEUP);
    ret = control_transfer_locked(this_cdc_dev, start, req.bmRequestType,
                                  req.bRequest, req.wValue, req.wIndex, 0, NULL);
    if (ret == ESP_OK) {
        CDC_ACM_ENTER_CRITICAL();
        SLIST_FOREACH(cdc_dev, &p_cdc_acm_obj->cdc_devices_list, list_entry) {
            if (cdc_dev->dev_hdl == this_cdc_dev->dev_hdl)
                cdc_dev->remote_wakeup_enabled = enable;
        }
        CDC_ACM_EXIT_CRITICAL();
    }
release_driver:
    xSemaphoreGive(p_cdc_acm_obj->open_close_mutex);
    return ret;
}

#endif // CDC_HOST_REMOTE_WAKE_SUPPORTED
