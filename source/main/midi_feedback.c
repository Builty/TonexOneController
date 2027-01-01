/*
 Copyright (C) 2026  Greg Smith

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

#include <math.h>
#include <string.h>
#include "sdkconfig.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "control.h"
#include "midi_control.h"
#include "midi_feedback.h"
#include "midi_helper.h"
#include "midi_serial.h"
#include "tonex_params.h"
#include "usb_midi_device.h"
#include "usb_comms.h"
#include "valeton_params.h"

#define MIDI_FEEDBACK_QUEUE_LENGTH       64
#define MIDI_FEEDBACK_PENDING_COUNT      32
#define MIDI_FEEDBACK_PENDING_TIMEOUT_MS 300
#define MIDI_FEEDBACK_SEND_INTERVAL_MS   20
#define MIDI_FEEDBACK_MAX_PARAMS         256

typedef enum
{
    MIDI_FEEDBACK_EVENT_PARAMETER,
    MIDI_FEEDBACK_EVENT_SNAPSHOT
} midi_feedback_event_type_t;

typedef struct
{
    midi_feedback_event_type_t type;
    midi_feedback_source_t source;
    uint16_t param;
    float value;
} midi_feedback_event_t;

typedef struct
{
    uint32_t sequence;
    TickType_t created;
    midi_feedback_source_t source;
    uint16_t param;
    float value;
    float tolerance;
    uint8_t valid;
} midi_feedback_pending_t;

static const char *TAG = "midi_feedback";
static QueueHandle_t feedback_queue;
static SemaphoreHandle_t pending_mux;
static midi_feedback_pending_t pending_parameters[MIDI_FEEDBACK_PENDING_COUNT];
static uint32_t pending_sequence;

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static void midi_feedback_send_preset_sysex(void)
{
    uint8_t sysex[96];
    char preset_name[MAX_PRESET_NAME_LENGTH];
    uint32_t preset_index = control_get_current_preset_index();
    uint32_t preset_order_index = control_get_current_preset_order_index();
    uint32_t preset_color = 0x00FF00;
    uint8_t name_length;
    uint16_t sysex_length = 0;

    preset_name[0] = '\0';
    control_get_current_preset_name(preset_name);
    name_length = (uint8_t)strnlen(preset_name, MAX_PRESET_NAME_LENGTH - 1);
    if (name_length > 32)
    {
        name_length = 32;
    }

    if ((usb_get_connected_modeller_type() == AMP_MODELLER_TONEX ||
         usb_get_connected_modeller_type() == AMP_MODELLER_TONEX_ONE ||
         usb_get_connected_modeller_type() == AMP_MODELLER_TONEX_ONE_PLUS ||
         usb_get_connected_modeller_type() == AMP_MODELLER_TONEX_PLUG) &&
        tonex_params_colors_get_color((uint16_t)preset_index, &preset_color) != ESP_OK)
    {
        preset_color = 0x00FF00;
    }

    sysex[sysex_length++] = 0xF0;
    sysex[sysex_length++] = 0x7D;
    sysex[sysex_length++] = 'T';
    sysex[sysex_length++] = 'O';
    sysex[sysex_length++] = 'N';
    sysex[sysex_length++] = 'E';
    sysex[sysex_length++] = 'X';
    sysex[sysex_length++] = 'P';
    sysex[sysex_length++] = 0x01;
    sysex[sysex_length++] = (uint8_t)(preset_order_index & 0x7F);
    sysex[sysex_length++] = (uint8_t)((preset_order_index >> 7) & 0x7F);
    sysex[sysex_length++] = name_length;

    for (uint8_t i = 0; i < name_length; i++)
    {
        sysex[sysex_length++] = (uint8_t)preset_name[i] & 0x7F;
    }

    uint8_t red = (uint8_t)((preset_color >> 16) & 0xFF);
    uint8_t green = (uint8_t)((preset_color >> 8) & 0xFF);
    uint8_t blue = (uint8_t)(preset_color & 0xFF);
    sysex[sysex_length++] = (uint8_t)(red >> 7);
    sysex[sysex_length++] = (uint8_t)(red & 0x7F);
    sysex[sysex_length++] = (uint8_t)(green >> 7);
    sysex[sysex_length++] = (uint8_t)(green & 0x7F);
    sysex[sysex_length++] = (uint8_t)(blue >> 7);
    sysex[sysex_length++] = (uint8_t)(blue & 0x7F);
    sysex[sysex_length++] = 0xF7;

    if (midi_serial_send_sysex(sysex, sysex_length) != ESP_OK)
    {
        ESP_LOGV(TAG, "Wired MIDI preset Sysex send unavailable");
    }
    if (usb_midi_device_send_sysex(sysex, sysex_length) != ESP_OK)
    {
        ESP_LOGV(TAG, "USB MIDI preset Sysex send unavailable");
    }
    if (midi_control_send_sysex(sysex, sysex_length, MIDI_FEEDBACK_SOURCE_MODELLER) != ESP_OK)
    {
        ESP_LOGV(TAG, "BLE MIDI preset Sysex send unavailable");
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static uint8_t midi_feedback_is_valeton(void)
{
    return usb_get_connected_modeller_type() == AMP_MODELLER_VALETON_GP5;
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static uint16_t midi_feedback_get_param_count(void)
{
    return midi_feedback_is_valeton() ? VALETON_GLOBAL_LAST : TONEX_GLOBAL_LAST;
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static uint8_t midi_feedback_is_action_cc(uint8_t cc)
{
    if (cc == 105 || cc == 127)
    {
        return 1;
    }

    if (midi_feedback_is_valeton())
    {
        return cc == 116 || cc == 117 || cc == 119;
    }

    return cc == 86 || cc == 87 || cc == 120 || cc == 121;
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static void midi_feedback_send_cc(midi_feedback_source_t source, uint8_t cc, uint8_t value)
{
    uint8_t channel = control_get_config_item_int(CONFIG_ITEM_MIDI_CHANNEL);
    if (channel > 0)
    {
        channel--;
    }
    if (channel > 15)
    {
        channel = 0;
    }

    if (source != MIDI_FEEDBACK_SOURCE_WIRED)
    {
        esp_err_t err = midi_serial_send_cc(channel, cc, value);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        {
            ESP_LOGW(TAG, "Wired MIDI send failed: %s", esp_err_to_name(err));
        }
    }

    if (source != MIDI_FEEDBACK_SOURCE_USB)
    {
        esp_err_t err = usb_midi_device_send_cc(channel, cc, value);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        {
            ESP_LOGW(TAG, "USB MIDI send failed: %s", esp_err_to_name(err));
        }
    }

    esp_err_t err = midi_control_send_cc(channel, cc, value, source);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGW(TAG, "BLE MIDI send failed: %s", esp_err_to_name(err));
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static uint8_t midi_feedback_value_to_midi(const tModellerParameter *param)
{
    float scaled;

    if (param->Type == MODELLER_PARAM_TYPE_SWITCH)
    {
        return param->Value >= 0.5f ? 127 : 0;
    }

    if (param->Max <= param->Min)
    {
        return 0;
    }

    scaled = ((param->Value - param->Min) / (param->Max - param->Min)) * 127.0f;
    if (scaled < 0.0f)
    {
        scaled = 0.0f;
    }
    else if (scaled > 127.0f)
    {
        scaled = 127.0f;
    }

    return (uint8_t)(scaled + 0.5f);
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static void midi_feedback_send_parameter(midi_feedback_source_t source, uint16_t param, float value)
{
    uint16_t param_count = midi_feedback_get_param_count();

    if (!control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE) ||
        !control_get_sync_complete() ||
        usb_get_connected_modeller_type() == AMP_MODELLER_NONE ||
        param >= param_count || param >= MIDI_FEEDBACK_MAX_PARAMS)
    {
        return;
    }

    for (uint16_t cc = 0; cc < 128; cc++)
    {
        if (midi_feedback_is_action_cc((uint8_t)cc))
        {
            continue;
        }

        uint16_t mapped_param = midi_helper_get_param_for_change_num((uint8_t)cc, 0, 0);
        if (mapped_param == param)
        {
            tModellerParameter *params = NULL;
            if (control_get_connected_modeller_params_locked_access(&params) == ESP_OK)
            {
                tModellerParameter parameter = params[param];
                control_release_connected_modeller_params_locked_access();
                parameter.Value = value;
                midi_feedback_send_cc(source, (uint8_t)cc, midi_feedback_value_to_midi(&parameter));
            }
            return;
        }
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static void midi_feedback_send_snapshot(void)
{
    uint8_t sent[MIDI_FEEDBACK_MAX_PARAMS] = {0};
    uint16_t param_count = midi_feedback_get_param_count();
    uint16_t sent_count = 0;

    if (!control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE) ||
        !control_get_sync_complete() ||
        usb_get_connected_modeller_type() == AMP_MODELLER_NONE)
    {
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(20));
    midi_feedback_send_preset_sysex();
    vTaskDelay(pdMS_TO_TICKS(MIDI_FEEDBACK_SEND_INTERVAL_MS));

    for (uint16_t cc = 0; cc < 128; cc++)
    {
        if (midi_feedback_is_action_cc((uint8_t)cc))
        {
            continue;
        }

        uint16_t param = midi_helper_get_param_for_change_num((uint8_t)cc, 0, 0);
        tModellerParameter *params = NULL;
        tModellerParameter parameter;

        if (param >= param_count || param >= MIDI_FEEDBACK_MAX_PARAMS || sent[param])
        {
            continue;
        }

        if (control_get_connected_modeller_params_locked_access(&params) != ESP_OK)
        {
            ESP_LOGW(TAG, "Unable to access modeller parameters for MIDI snapshot");
            break;
        }
        parameter = params[param];
        control_release_connected_modeller_params_locked_access();

        sent[param] = 1;
        midi_feedback_send_cc(MIDI_FEEDBACK_SOURCE_MODELLER, (uint8_t)cc, midi_feedback_value_to_midi(&parameter));
        sent_count++;

        if (!control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE) ||
            !control_get_sync_complete() ||
            usb_get_connected_modeller_type() == AMP_MODELLER_NONE)
        {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(MIDI_FEEDBACK_SEND_INTERVAL_MS));
    }

    ESP_LOGI(TAG, "Preset snapshot sent: %u mapped parameters", (unsigned)sent_count);
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
static void midi_feedback_task(void *arg)
{
    midi_feedback_event_t event;

    while (1)
    {
        if (xQueueReceive(feedback_queue, &event, portMAX_DELAY) != pdTRUE)
        {
            continue;
        }

        if (event.type == MIDI_FEEDBACK_EVENT_SNAPSHOT)
        {
            midi_feedback_send_snapshot();
        }
        else
        {
            midi_feedback_send_parameter(event.source, event.param, event.value);
        }

        // don't hog CPU
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_init(void)
{
    feedback_queue = xQueueCreate(MIDI_FEEDBACK_QUEUE_LENGTH, sizeof(midi_feedback_event_t));
    if (feedback_queue == NULL)
    {
        ESP_LOGE(TAG, "Unable to create MIDI feedback queue");
        return;
    }

    // create mutex
    pending_mux = xSemaphoreCreateMutex();
    if (pending_mux == NULL)
    {
        ESP_LOGE(TAG, "midi_feedback_init Mutex create failed!");
        return;
    }

    if (xTaskCreate(midi_feedback_task, "MIDIFB", 4096, NULL, 5, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Unable to create MIDI feedback task");
        vQueueDelete(feedback_queue);
        feedback_queue = NULL;
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_request_snapshot(void)
{
    midi_feedback_event_t event = {
        .type = MIDI_FEEDBACK_EVENT_SNAPSHOT,
        .source = MIDI_FEEDBACK_SOURCE_MODELLER,
        .param = 0,
        .value = 0.0f
    };

    if ((feedback_queue == NULL) || !control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE) || !control_get_sync_complete())
    {
        return;
    }

    if (xQueueSend(feedback_queue, &event, 0) != pdTRUE)
    {
        ESP_LOGW(TAG, "MIDI feedback queue full; snapshot request dropped");
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_mark_parameter_source(midi_feedback_source_t source, uint16_t param, float value)
{
    TickType_t now = xTaskGetTickCount();
    int8_t selected = -1;
    float tolerance = 0.01f;
    tModellerParameter *params = NULL;

    if (feedback_queue == NULL || source == MIDI_FEEDBACK_SOURCE_MODELLER ||
        !control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE))
    {
        return;
    }

    if ((param < midi_feedback_get_param_count()) && control_get_connected_modeller_params_locked_access(&params) == ESP_OK)
    {
        if ((params[param].Type != MODELLER_PARAM_TYPE_SWITCH) && (params[param].Max > params[param].Min))
        {
            tolerance = ((params[param].Max - params[param].Min) / 127.0f) + 0.0001f;
        }
        control_release_connected_modeller_params_locked_access();
    }

    if (xSemaphoreTake(pending_mux, pdMS_TO_TICKS(200)) == pdTRUE)
    {
        for (uint8_t i = 0; i < MIDI_FEEDBACK_PENDING_COUNT; i++)
        {
            if (pending_parameters[i].valid && (TickType_t)(now - pending_parameters[i].created) >= pdMS_TO_TICKS(MIDI_FEEDBACK_PENDING_TIMEOUT_MS))
            {
                pending_parameters[i].valid = 0;
            }
            if (!pending_parameters[i].valid && selected < 0)
            {
                selected = (int8_t)i;
            }
        }

        if (selected < 0)
        {
            selected = (int8_t)(pending_sequence % MIDI_FEEDBACK_PENDING_COUNT);
        }

        pending_parameters[(uint8_t)selected].sequence = ++pending_sequence;
        pending_parameters[(uint8_t)selected].created = now;
        pending_parameters[(uint8_t)selected].source = source;
        pending_parameters[(uint8_t)selected].param = param;
        pending_parameters[(uint8_t)selected].value = value;
        pending_parameters[(uint8_t)selected].tolerance = tolerance;
        pending_parameters[(uint8_t)selected].valid = 1;

        xSemaphoreGive(pending_mux);
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_clear_parameter_source(midi_feedback_source_t source, uint16_t param, float value)
{
    if (xSemaphoreTake(pending_mux, pdMS_TO_TICKS(200)) == pdTRUE)
    {
        for (uint8_t i = 0; i < MIDI_FEEDBACK_PENDING_COUNT; i++)
        {
            if (pending_parameters[i].valid && (pending_parameters[i].source == source) &&
                (pending_parameters[i].param == param) && 
                (fabsf(pending_parameters[i].value - value) < 0.0001f))
            {
                pending_parameters[i].valid = 0;
                break;
            }
        }
        xSemaphoreGive(pending_mux);
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_queue_parameter(midi_feedback_source_t source, uint16_t param, float value)
{
    midi_feedback_event_t event = {
        .type = MIDI_FEEDBACK_EVENT_PARAMETER,
        .source = source,
        .param = param,
        .value = value
    };

    if (feedback_queue != NULL && control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE) && xQueueSend(feedback_queue, &event, 0) != pdTRUE)
    {
        ESP_LOGW(TAG, "MIDI feedback queue full; parameter update dropped");
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_parameter_changed(uint16_t param, float value)
{
    uint32_t latest_exact_sequence = 0;
    int8_t matched_index = -1;
    TickType_t now = xTaskGetTickCount();

    if ((feedback_queue == NULL) || !control_get_config_item_int(CONFIG_ITEM_MIDI_FEEDBACK_ENABLE) || !control_get_sync_complete())
    {
        return;
    }

    if (xSemaphoreTake(pending_mux, pdMS_TO_TICKS(200)) == pdTRUE)
    {
        for (uint8_t i = 0; i < MIDI_FEEDBACK_PENDING_COUNT; i++)
        {
            midi_feedback_pending_t *pending = &pending_parameters[i];
            if (pending->valid && (TickType_t)(now - pending->created) >= pdMS_TO_TICKS(MIDI_FEEDBACK_PENDING_TIMEOUT_MS))
            {
                pending->valid = 0;
            }
            
            if (pending->valid && pending->param == param)
            {
                if (fabsf(pending->value - value) <= pending->tolerance && (pending->sequence >= latest_exact_sequence))
                {
                    latest_exact_sequence = pending->sequence;
                    matched_index = (int8_t)i;
                }
            }
        }
        
        if (matched_index >= 0)
        {
            pending_parameters[(uint8_t)matched_index].valid = 0;
        }
        xSemaphoreGive(pending_mux);
    }

    if (matched_index < 0)
    {
        midi_feedback_queue_parameter(MIDI_FEEDBACK_SOURCE_MODELLER, param, value);
    }
}

/****************************************************************************
* NAME:        
* DESCRIPTION: 
* PARAMETERS:  
* RETURN:      
* NOTES:       
*****************************************************************************/
void midi_feedback_clear_pending_sources(void)
{
    if (xSemaphoreTake(pending_mux, pdMS_TO_TICKS(200)) == pdTRUE)
    {
        memset(pending_parameters, 0, sizeof(pending_parameters));
        xSemaphoreGive(pending_mux);
    }
}
