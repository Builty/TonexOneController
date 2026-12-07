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

#ifndef _MIDI_SERIAL_H
#define _MIDI_SERIAL_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

void midi_serial_init(void);
esp_err_t midi_serial_send_cc(uint8_t channel, uint8_t cc, uint8_t value);
esp_err_t midi_serial_send_sysex(const uint8_t* data, uint16_t length);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif