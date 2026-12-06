/*
 Copyright (C) 2024  Greg Smith

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
 
*/


#ifndef _USB_COMMS_H
#define _USB_COMMS_H

#include "usb/usb_host.h"
#include "midi_feedback.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IK_MULTIMEDIA_USB_VENDOR        0x1963
#define TONEX_ONE_PRODUCT_ID            0x00D1
#define TONEX_PRODUCT_ID                0x0068
#define TONEX_ONE_PLUS_PRODUCT_ID       0x00EB
#define TONEX_PLUG_PRODUCT_ID           0x00D5

#define VALETON_USB_VENDOR              0x84EF
#define VALETON_GP5_PRODUCT_ID          0x0184


// Amp Modeller types
enum AmpModellers
{
    AMP_MODELLER_NONE,
    AMP_MODELLER_TONEX_ONE,
    AMP_MODELLER_TONEX,     // full size pedal with 3 footswitches
    AMP_MODELLER_VALETON_GP5,
    AMP_MODELLER_TONEX_ONE_PLUS,
    AMP_MODELLER_TONEX_PLUG,
};

enum USB_Commands
{
    USB_COMMAND_SET_PRESET,
    USB_COMMAND_MODIFY_PARAMETER,
    USB_COMMAND_LOAD_PRESET_TO_SLOT_A,
    USB_COMMAND_LOAD_PRESET_TO_SLOT_B,
    USB_COMMAND_SAVE_PRESET,
    USB_COMMAND_SET_AB_SLOTS,
    USB_COMMAND_REQUEST_TUNER
};

typedef struct 
{
    usb_host_client_handle_t client_hdl;
    uint8_t dev_addr;
    usb_device_handle_t dev_hdl;
    uint32_t actions;
} class_driver_t;

typedef struct 
{
    uint8_t Command;
    uint32_t Payload;
    float PayloadFloat;
} tUSBMessage;

void init_usb_comms(void);

// thread safe public API
void usb_set_preset(uint32_t preset);
void usb_modify_parameter(uint16_t index, float value);
void usb_modify_parameter_from_source(uint16_t index, float value, midi_feedback_source_t source);
void usb_load_preset_to_slot_a(uint32_t preset);
void usb_load_preset_to_slot_b(uint32_t preset);
void usb_set_ab_slots(uint32_t preset_a, uint32_t preset_b);
void usb_save_preset(void);
uint8_t usb_get_max_presets_for_connected_modeller(void);
uint8_t usb_get_first_preset_index_for_connected_modeller(void);
uint8_t usb_get_connected_modeller_type(void);
void usb_request_tuner(uint8_t state);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif