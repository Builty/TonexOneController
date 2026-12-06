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

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    MIDI_FEEDBACK_SOURCE_MODELLER,
    MIDI_FEEDBACK_SOURCE_BLE_CENTRAL,
    MIDI_FEEDBACK_SOURCE_BLE_PERIPHERAL,
    MIDI_FEEDBACK_SOURCE_WIRED,
    MIDI_FEEDBACK_SOURCE_USB,
    MIDI_FEEDBACK_SOURCE_LOCAL
} midi_feedback_source_t;

void midi_feedback_init(void);
void midi_feedback_request_snapshot(void);
void midi_feedback_mark_parameter_source(midi_feedback_source_t source, uint16_t param, float value);
void midi_feedback_clear_parameter_source(midi_feedback_source_t source, uint16_t param, float value);
void midi_feedback_queue_parameter(midi_feedback_source_t source, uint16_t param, float value);
void midi_feedback_parameter_changed(uint16_t param, float value);
void midi_feedback_clear_pending_sources(void);

#ifdef __cplusplus
}
#endif
