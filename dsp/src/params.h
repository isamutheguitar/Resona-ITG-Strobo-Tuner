// Copyright (C) 2026 Isamu Sam (isamutheguitar)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
// params.h: parameters and tuning preset tables for ITG STROBO TUNER DSP.
#ifndef PARAMS_H
#define PARAMS_H

#include <stdint.h>
#include <resona/module.h>

enum Param : uint32_t {
    P_MUTE = 0,
    P_REF_PITCH = 1,
    P_PRESET = 2,
    P_COUNT = 3,
};

enum TuningPreset : uint32_t {
    PRESET_EQUAL = 0,
    PRESET_BFTS_OPEN = 1,
    PRESET_BFTS_12F = 2,
    PRESET_SWEET_GTR = 3,
    PRESET_SWEET_BASS = 4,
    PRESET_7_STRING = 5,
    PRESET_COUNT = 6,
};

static const char *const kMuteChoices[2] = {
    "THRU",
    "MUTE",
};

static const char *const kPresetChoices[PRESET_COUNT] = {
    "EQUAL",
    "BFTS OPEN",
    "BFTS 12F",
    "SWEET GTR",
    "SWEET BASS",
    "7-STRING",
};

// name (<= 12 chars), min, max, default, unit
const resona_param kParams[P_COUNT] = {
    {"MUTE",      0.0f,   1.0f,   0.0f,   ""},
    {"REF PITCH", 425.0f, 455.0f, 440.0f, "Hz"},
    {"PRESET",    0.0f,   5.0f,   0.0f,   ""},
};

const resona_param_ext kParamExt[P_COUNT] = {
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, 2u, kMuteChoices},
    {RESONA_PARAM_STEPPED, 0.5f, 0u, nullptr},
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, PRESET_COUNT, kPresetChoices},
};

// Chromatic offset table in cents indexed by (midi_note % 12):
//  0=C, 1=C#, 2=D, 3=D#, 4=E, 5=F, 6=F#, 7=G, 8=G#, 9=A, 10=A#, 11=B
static constexpr float kPresetOffsetsCents[PRESET_COUNT][12] = {
    // 0: EQUAL (Equal Temperament)
    {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    // 1: BFTS OPEN (E:-2.0, A:-2.0, D:-2.0, G:-2.0, B:-1.0)
    {0.0f, 0.0f, -2.0f, 0.0f, -2.0f, 0.0f, 0.0f, -2.0f, 0.0f, -2.0f, 0.0f, -1.0f},
    // 2: BFTS 12F (G:+1.0, B:+1.0)
    {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f},
    // 3: SWEET GTR (E:-2.4, A:-2.0, D:-1.6, G:-1.2, B:-1.8)
    {0.0f, 0.0f, -1.6f, 0.0f, -2.4f, 0.0f, 0.0f, -1.2f, 0.0f, -2.0f, 0.0f, -1.8f},
    // 4: SWEET BASS (B:-3.0, E:-2.5, A:-1.5, D:-0.5, G:0.0)
    {0.0f, 0.0f, -0.5f, 0.0f, -2.5f, 0.0f, 0.0f, 0.0f, 0.0f, -1.5f, 0.0f, -3.0f},
    // 5: 7-STRING (B:-3.5, E:-2.8, A:-2.0, D:-1.6, G:-1.2)
    {0.0f, 0.0f, -1.6f, 0.0f, -2.8f, 0.0f, 0.0f, -1.2f, 0.0f, -2.0f, 0.0f, -3.5f},
};

#endif
