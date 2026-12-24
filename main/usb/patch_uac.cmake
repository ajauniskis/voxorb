# shortcut: matches UAC 1.3.2 source snippets; update when the pinned component changes.
set(header "${UAC_COMPONENT_DIR}/include/usb_device_uac.h")
set(source "${UAC_COMPONENT_DIR}/usb_device_uac.c")
file(READ "${header}" header_text)
file(READ "${source}" source_text)

# Pinned UAC exposes host mute writes only; GET_CUR must read the touchscreen's shared state.
set(old "typedef void (*uac_set_mute_cb_t)(uint32_t mute, void *cb_ctx);")
set(new "${old}\ntypedef uint32_t (*uac_get_mute_cb_t)(void *cb_ctx);")
if(NOT header_text MATCHES "uac_get_mute_cb_t")
    string(REPLACE "${old}" "${new}" header_text "${header_text}")
endif()
set(old "uac_set_mute_cb_t set_mute_cb;")
set(new "${old}\n    uac_get_mute_cb_t get_mute_cb;           /*!< callback to read current mute state */")
if(NOT header_text MATCHES "uac_get_mute_cb_t get_mute_cb")
    string(REPLACE "${old}" "${new}" header_text "${header_text}")
endif()
if(NOT header_text MATCHES "uac_get_mute_cb_t get_mute_cb")
    message(FATAL_ERROR "Unsupported usb_device_uac mute API")
endif()
file(WRITE "${header}" "${header_text}")

set(old "s_uac_device->user_cfg.set_mute_cb = config->set_mute_cb;")
set(new "${old}\n    s_uac_device->user_cfg.get_mute_cb = config->get_mute_cb;")
if(NOT source_text MATCHES "user_cfg.get_mute_cb = config->get_mute_cb")
    string(REPLACE "${old}" "${new}" source_text "${source_text}")
endif()
if(NOT source_text MATCHES "user_cfg.get_mute_cb")
    message(FATAL_ERROR "Unsupported usb_device_uac mute implementation")
endif()

# OTA startup confirmation requires USB PHY initialization to succeed.
set(phy_signature "static esp_err_t usb_phy_init(void)")
set(phy_return "    return usb_new_phy(&phy_conf, &s_uac_device->phy_hdl);")
set(phy_check "        ESP_RETURN_ON_ERROR(usb_phy_init(), TAG, \"Failed to initialize USB PHY\");")
string(REPLACE "static void usb_phy_init(void)" "${phy_signature}" source_text "${source_text}")
string(REPLACE "    usb_new_phy(&phy_conf, &s_uac_device->phy_hdl);" "${phy_return}" source_text "${source_text}")
string(REPLACE "        usb_phy_init();" "${phy_check}" source_text "${source_text}")
string(FIND "${source_text}" "${phy_signature}" phy_signature_pos)
string(FIND "${source_text}" "${phy_return}" phy_return_pos)
string(FIND "${source_text}" "${phy_check}" phy_check_pos)
if(phy_signature_pos LESS 0 OR phy_return_pos LESS 0 OR phy_check_pos LESS 0)
    message(FATAL_ERROR "Unsupported usb_device_uac USB PHY initialization")
endif()
# In a composite device a bus reset may leave the periodic UAC worker polling.
# Report the host's actual microphone interface selection to the application.
set(old "static uac_device_t *s_uac_device = NULL;")
set(new "extern void voxorb_usb_mic_interface_changed(bool active);\n\n${old}")
if(NOT source_text MATCHES "extern void voxorb_usb_mic_interface_changed")
    string(REPLACE "${old}" "${new}" source_text "${source_text}")
endif()
set(old "TU_LOG2(\"Microphone interface closed\");\n        s_uac_device->mic_data_size = 0;\n        s_uac_device->mic_active = false;")
set(new "${old}\n        voxorb_usb_mic_interface_changed(false);")
if(NOT source_text MATCHES "voxorb_usb_mic_interface_changed\\(false\\)")
    string(REPLACE "${old}" "${new}" source_text "${source_text}")
endif()
set(old "xTaskNotifyGive(s_uac_device->mic_task_handle);")
set(new "voxorb_usb_mic_interface_changed(true);\n        ${old}")
if(NOT source_text MATCHES "voxorb_usb_mic_interface_changed\\(true\\)")
    string(REPLACE "${old}" "${new}" source_text "${source_text}")
endif()
if(NOT source_text MATCHES "extern void voxorb_usb_mic_interface_changed" OR
   NOT source_text MATCHES "voxorb_usb_mic_interface_changed\\(false\\)" OR
   NOT source_text MATCHES "voxorb_usb_mic_interface_changed\\(true\\)")
    message(FATAL_ERROR "Unsupported usb_device_uac microphone interface callbacks")
endif()
# Replace the vendor volume path, which uses its own setting and speaker-sized arrays.
set(feature_get [=[
#include "mic_volume.h"

_Static_assert(UAC2_ENTITY_SPK_FEATURE_UNIT == VOXORB_MIC_FEATURE_UNIT,
               "Microphone feature-unit ID must agree with the control handlers");
_Static_assert(AUDIO_FU_CTRL_VOLUME == VOXORB_MIC_VOLUME_SELECTOR,
               "Volume selector must agree with the control handlers");

static bool tud_audio_feature_unit_get_request(uint8_t rhport, audio_control_request_t const *request)
{
    const tusb_control_request_t *setup = (const tusb_control_request_t *)request;
    if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        uint8_t response[8];
        const size_t size = mic_volume_get((const uint8_t *)setup, response);
        return size && tud_audio_buffer_and_schedule_control_xfer(rhport, setup, response, size);
    }
    TU_VERIFY(request->bmRequestType == 0xa1 && request->bInterface == VOXORB_AUDIO_CONTROL_INTERFACE &&
              request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT && request->bChannelNumber == 0 &&
              request->bControlSelector == AUDIO_FU_CTRL_MUTE && request->bRequest == AUDIO_CS_REQ_CUR);
    audio_control_cur_1_t mute = {
        .bCur = s_uac_device->user_cfg.get_mute_cb(s_uac_device->user_cfg.cb_ctx),
    };
    return tud_audio_buffer_and_schedule_control_xfer(rhport, setup, &mute, sizeof(mute));
}

static bool tud_audio_feature_unit_set_request(uint8_t rhport, audio_control_request_t const *request, uint8_t const *buf)
{
    (void)rhport;
    if (request->bControlSelector == AUDIO_FU_CTRL_VOLUME) {
        return mic_volume_set((const uint8_t *)request, buf);
    }
    TU_VERIFY(request->bmRequestType == 0x21 && request->bInterface == VOXORB_AUDIO_CONTROL_INTERFACE &&
              request->bEntityID == UAC2_ENTITY_SPK_FEATURE_UNIT && request->bChannelNumber == 0 &&
              request->bControlSelector == AUDIO_FU_CTRL_MUTE && request->bRequest == AUDIO_CS_REQ_CUR &&
              request->wLength == sizeof(audio_control_cur_1_t) && buf && buf[0] <= 1);
    s_uac_device->user_cfg.set_mute_cb(buf[0], s_uac_device->user_cfg.cb_ctx);
    return true;
}

]=])
if(source_text MATCHES "mic_volume_get")
    string(FIND "${source_text}" "#include \"mic_volume.h\"" feature_start)
else()
    string(FIND "${source_text}" "static bool tud_audio_feature_unit_get_request(" feature_start)
endif()
string(FIND "${source_text}" "// Application Callback API Implementations" callback_start)
if(feature_start LESS 0 OR callback_start LESS feature_start)
    message(FATAL_ERROR "Unsupported usb_device_uac feature unit handlers")
endif()
string(SUBSTRING "${source_text}" 0 ${feature_start} source_prefix)
string(SUBSTRING "${source_text}" ${callback_start} -1 source_suffix)
set(source_text "${source_prefix}${feature_get}${source_suffix}")
file(WRITE "${source}" "${source_text}")

set(descriptors "${UAC_COMPONENT_DIR}/tusb_uac/uac_descriptors.h")
file(READ "${descriptors}" descriptor_text)
if(NOT descriptor_text MATCHES "VOXORB_AUDIO_STATUS_DESC")
    set(old "#if MIC_CHANNEL_NUM\n#define TUD_AUDIO_MIC_DESCRIPTOR")
    set(new [=[
#if defined(VOXORB_AUDIO_STATUS_EP)
#define VOXORB_AUDIO_STATUS_COUNT 1
#define VOXORB_AUDIO_STATUS_LEN TUD_AUDIO_DESC_STD_AC_INT_EP_LEN
#define VOXORB_AUDIO_STATUS_DESC TUD_AUDIO_DESC_STD_AC_INT_EP(VOXORB_AUDIO_STATUS_EP, 8),
#else
#define VOXORB_AUDIO_STATUS_COUNT 0
#define VOXORB_AUDIO_STATUS_LEN 0
#define VOXORB_AUDIO_STATUS_DESC
#endif

#if MIC_CHANNEL_NUM
#define TUD_AUDIO_MIC_DESCRIPTOR]=])
    string(REPLACE "${old}" "${new}" descriptor_text "${descriptor_text}")
    string(REPLACE [=[/*_nEPs*/ 0x00, /*_stridx*/ _stridx),\
    /* Class-Specific AC Interface Header Descriptor(4.7.2) */\
    TUD_AUDIO_DESC_CS_AC(/*_bcdADC*/ 0x0200, /*_category*/ AUDIO_FUNC_MICROPHONE]=]
        [=[/*_nEPs*/ VOXORB_AUDIO_STATUS_COUNT, /*_stridx*/ _stridx),\
    /* Class-Specific AC Interface Header Descriptor(4.7.2) */\
    TUD_AUDIO_DESC_CS_AC(/*_bcdADC*/ 0x0200, /*_category*/ AUDIO_FUNC_MICROPHONE]=]
        descriptor_text "${descriptor_text}")
    string(REPLACE [=[/*_stridx*/ 0x00, MIC_CTRL),\
    /* Standard AS Interface Descriptor(4.9.1) */\]=]
        [=[/*_stridx*/ 0x00, MIC_CTRL),\
    VOXORB_AUDIO_STATUS_DESC\
    /* Standard AS Interface Descriptor(4.9.1) */\]=]
        descriptor_text "${descriptor_text}")
    string(REPLACE [=[+ TUD_AUDIO_DESC_CS_AC_TOTAL_LEN\
    /* Interface 1, Alternate 0 */\]=]
        [=[+ TUD_AUDIO_DESC_CS_AC_TOTAL_LEN\
    + VOXORB_AUDIO_STATUS_LEN\
    /* Interface 1, Alternate 0 */\]=]
        descriptor_text "${descriptor_text}")
endif()
string(FIND "${descriptor_text}" "/*_nEPs*/ VOXORB_AUDIO_STATUS_COUNT" status_count_pos)
string(FIND "${descriptor_text}" "+ VOXORB_AUDIO_STATUS_LEN" status_length_pos)
string(FIND "${descriptor_text}" "    VOXORB_AUDIO_STATUS_DESC" status_descriptor_pos)
if(status_count_pos LESS 0 OR status_length_pos LESS 0 OR status_descriptor_pos LESS 0)
    message(FATAL_ERROR "Unsupported usb_device_uac microphone descriptors")
endif()
file(WRITE "${descriptors}" "${descriptor_text}")

set(uac_config "${UAC_COMPONENT_DIR}/tusb_uac/uac_config.h")
file(READ "${uac_config}" uac_config_text)
set(old "#if MIC_CHANNEL_NUM == 1\n#define MIC_CTRL      IN_CTRL_CH_VALUE, IN_CTRL_CH_VALUE\n#elif MIC_CHANNEL_NUM == 2\n#define MIC_CTRL      IN_CTRL_CH_VALUE, IN_CTRL_CH_VALUE, IN_CTRL_CH_VALUE")
set(new "#if MIC_CHANNEL_NUM == 1\n#define MIC_CTRL      U32_TO_U8S_LE((AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS) | (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS)), U32_TO_U8S_LE(AUDIO_CTRL_NONE)\n#elif MIC_CHANNEL_NUM == 2\n#define MIC_CTRL      U32_TO_U8S_LE(AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS), U32_TO_U8S_LE(AUDIO_CTRL_NONE), U32_TO_U8S_LE(AUDIO_CTRL_NONE)")
string(REPLACE "${old}" "${new}" uac_config_text "${uac_config_text}")
# Upgrade component trees configured before master volume support.
string(REPLACE "#if MIC_CHANNEL_NUM == 1\n#define MIC_CTRL      U32_TO_U8S_LE(AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS),"
               "#if MIC_CHANNEL_NUM == 1\n#define MIC_CTRL      U32_TO_U8S_LE((AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS) | (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS)),"
               uac_config_text "${uac_config_text}")
string(FIND "${uac_config_text}" "#define MIC_CTRL      U32_TO_U8S_LE((AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS) | (AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS)), U32_TO_U8S_LE(AUDIO_CTRL_NONE)" mic_ctrl_pos)
string(FIND "${uac_config_text}" "#define MIC_CTRL      U32_TO_U8S_LE(AUDIO_CTRL_RW << AUDIO_FEATURE_UNIT_CTRL_MUTE_POS), U32_TO_U8S_LE(AUDIO_CTRL_NONE), U32_TO_U8S_LE(AUDIO_CTRL_NONE)" stereo_ctrl_pos)
if(mic_ctrl_pos LESS 0 OR stereo_ctrl_pos LESS 0)
    message(FATAL_ERROR "Unsupported usb_device_uac microphone feature controls")
endif()
file(WRITE "${uac_config}" "${uac_config_text}")

# Stereo diagnostic builds must advertise left/right slots so Linux exposes two channels.
# Restore the mono channel config when a later normal build reuses this tree.
if(CONFIG_VOXORB_DIAGNOSTIC_STEREO)
    string(REPLACE "AUDIO_CHANNEL_CONFIG_FRONT_CENTER" "AUDIO_CHANNEL_CONFIG_FRONT_LEFT | AUDIO_CHANNEL_CONFIG_FRONT_RIGHT" descriptor_text "${descriptor_text}")
else()
    string(REPLACE "AUDIO_CHANNEL_CONFIG_FRONT_LEFT | AUDIO_CHANNEL_CONFIG_FRONT_RIGHT" "AUDIO_CHANNEL_CONFIG_FRONT_CENTER" descriptor_text "${descriptor_text}")
endif()
file(WRITE "${descriptors}" "${descriptor_text}")

# TinyUSB calls the audio completion callback even after a short OUT packet.
# Seed the feature unit's payload so missing mute or volume bytes are invalid.
set(audio_device "${TUSB_COMPONENT_DIR}/src/class/audio/audio_device.c")
file(READ "${audio_device}" tinyusb_text)
set(old [=[    TU_VERIFY(tud_control_xfer(rhport, p_request, _audiod_fct[func_id].ctrl_buf, _audiod_fct[func_id].ctrl_buf_sz));]=])
set(new [=[    const uint16_t voxorb_feature_unit = (VOXORB_MIC_FEATURE_UNIT << 8) | VOXORB_AUDIO_CONTROL_INTERFACE;
    if (p_request->bmRequestType == 0x21 && p_request->wIndex == voxorb_feature_unit) {
      memset(_audiod_fct[func_id].ctrl_buf, 0x7f, _audiod_fct[func_id].ctrl_buf_sz);
    }

    TU_VERIFY(tud_control_xfer(rhport, p_request, _audiod_fct[func_id].ctrl_buf, _audiod_fct[func_id].ctrl_buf_sz));]=])
if(NOT tinyusb_text MATCHES "voxorb_feature_unit")
    string(REPLACE "${old}" "${new}" tinyusb_text "${tinyusb_text}")
endif()
if(NOT tinyusb_text MATCHES "voxorb_feature_unit")
    message(FATAL_ERROR "Unsupported TinyUSB audio control receive path")
endif()
file(WRITE "${audio_device}" "${tinyusb_text}")
