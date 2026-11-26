# EP0 Control Request Close Contract

This library is implemented based on ESP-IDF 5.5.4 of CDC. The RTOS timeout indicates USB Host
The EP0 request has been canceled or returned; `usb_transfer_t.timeout_ms` is not supported in this IDF.

## Ownership and call order

- The control submission and device shutdown are shared by `open_close_mutex`. First, verify that the handle is still in the device list, and then access the object.
- The submission for the settings `ctrl_in_flight` is successful. Only the control completion callback can revoke this USB Host ownership.
- Timeout or abnormal completion is set to `ctrl_faulted`. Subsequent requests will return with `ESP_ERR_INVALID_STATE`. Late callbacks also do not allow old objects to receive requests again.
- `ctrl_xfer_cb` Send the completion signal first, and announce the completion status in the critical area later; after the announcement, no more access to the device or transmission of objects will be made.
- The callback and Host library processes occur in different tasks/core. When the callback arrives, USBH may not have decremented the pending count of control requests yet. Therefore, the host library processing must wait for the callback to complete before it can be closed.

The USB Host library event tasks must be unique.
`usb_host_lib_handle_events()` will be called upon upon its return.
`cdc_acm_host_notify_lib_events_processed()` includes the return of the bounded waiting timeout.
The current access is located in the [BSP's TX USB runtime](../bsp/src/mic_tx_usb/runtime.c). The event waiting time is 100 ms.
Notifications can only be sent by this unique task, and cannot be impersonated by CDC callbacks or timers.
When notifications are missed, the driver will conservatively retain the completed control objects, rather than risk releasing them.

`cdc_acm_host_close()` applies zero waiting for the mutually exclusive lock; the call is still locked and the callback is not yet complete.
Or the Host has not passed the above cleanup check and returns `ESP_ERR_NOT_FINISHED`.
The caller must retain the handle and retry later. Interfaces, semaphores, transfer objects, and devices are cleaned up after ownership checking.

The custom control requests and remote wakeup share this submission path. Previously, each device had its own path.
`ctrl_mux` has been replaced by the same lifecycle lock. The lock waiting and completion waiting share a 5-second deadline.
The ordinary BULK OUT uses its own completion signal, which is not mixed with the callback context of control transmission.

## Failure boundary

EP0 is managed by USBH, and no halt/flush operations for the regular BULK endpoint are called on it.
If the request never completes and the device remains connected, the driver will continue to retain this fault object, and the call will still be returned promptly.
This behavior avoids panics and premature releases. However, it does not promise that malfunctioning devices will be able to recover on their own, nor does it automatically disconnect the VBUS.

## Regression verification

The following is the historical regression range. Old scripts can be found in the Git history before this change.
The `IDF_PATH` can be used to specify the ESP-IDF 5.5.4 source code path.
Test extraction for production control sending, closing, callbacks, and IDF `usbh_dev_close`. Coverage:

- After the normal completion, the Host's pending count will not be cleared until it is done; after clearing, it will be released normally.
- After the timeout, the process will be closed repeatedly without releasing the object, and the blocking time will not be accumulated.
- Late callbacks are interleaved with closures; after the callback is completed, the Host is still waiting to process the notification.
- Short responses, exceptional completion, submission failures, mutex competition, and expired handles.
- The control callback is completed after the device is disconnected, and then it can be safely closed.

USB: The RTOS scheduling and resource release use deterministic mock; this test does not replace real machine fault injection or panic backtracking.
