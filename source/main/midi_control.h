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


#ifndef _MIDI_H
#define _MIDI_H

#include "esp_err.h"
#include "midi_feedback.h"

#ifdef __cplusplus
extern "C" {
#endif

void midi_init(void);
void midi_delete_bluetooth_bonds(void);
esp_err_t midi_control_send_cc(uint8_t channel, uint8_t cc, uint8_t value, midi_feedback_source_t source);
esp_err_t midi_control_send_sysex(const uint8_t* data, uint16_t length, midi_feedback_source_t source);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif