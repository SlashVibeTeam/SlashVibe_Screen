#include "sdkconfig.h"
#include "bsp/usb_audio.h"
#include "bsp/usb_device.h"
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
#include "usb_device_uac.h"
#endif

bool usb_audio_runtime_speaker_active(void)
{
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    return uac_device_spk_active();
#else
    return false;
#endif
}

bool usb_audio_runtime_is_streaming(void)
{
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    return uac_device_mic_active() || uac_device_spk_active();
#else
    return false;
#endif
}

bool usb_audio_runtime_is_active(void)
{
    if(!usb_audio_runtime_is_streaming()) return false;
    bsp_usb_device_status_t status;
    bsp_usb_device_get_status(&status);
    return status.mounted && !status.suspended;
}

void usb_audio_runtime_reset(void)
{
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    /* Attach and detach both mean a new enumeration: start unmuted. */
    uac_device_mic_set_mute(false);
    uac_device_mic_reset();
    uac_device_spk_reset();
#endif
}

void usb_audio_runtime_suspend(bool suspended)
{
#if CONFIG_SLASHVIBE_USB_AUDIO_ENABLE
    uac_device_mic_suspend(suspended);
    uac_device_spk_suspend(suspended);
#else
    (void)suspended;
#endif
}
