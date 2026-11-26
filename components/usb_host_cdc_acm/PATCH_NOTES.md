# SlashVibe CDC host lifecycle patch

Base: Espressif `usb_host_cdc_acm` 2.4.0, registry component hash
`f3893a5e117c65f3c4d90d282bbb43624a2fec4144532e5c72223e69bd1b00e9`.

The upstream close path uses `ESP_ERROR_CHECK()` for endpoint reset and
interface release. A POGO disconnect can therefore turn an expected USB Host
cleanup race into `abort()` and reboot the ESP32-P4.

Local changes are intentionally limited to lifecycle handling:

- serialize blocking BULK OUT with open/close;
- mark DEV_GONE before notifying the application;
- prevent IN/notification polling from being resubmitted while closing;
- retain the device object when interfaces still have pending URBs;
- return `ESP_ERR_NOT_FINISHED` for retryable cleanup instead of aborting;
- free transfers and the device object only after all claimed interfaces have
  been released.
- return/log transient descriptor, submit, resume, and deregistration failures
  instead of aborting the complete P4 application during a power-on attach race.

Descriptor parsing, CDC ACM requests, endpoint formats, and public protocol
behavior remain upstream 2.4.0.
