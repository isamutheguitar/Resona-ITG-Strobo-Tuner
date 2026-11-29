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
// main.cpp: Resona module glue for ITG STROBO TUNER DSP.
#include <resona/math.h>
#include <resona/module.h>
#include <resona/parameters.h>
#include <resona/ui.h>

#include "dsp.h"
#include "ui.h"

namespace {

struct State {
    Dsp dsp;
    resona_parameter_inbox changes;
    Screen screen;
};

void init(void *s, const resona_host *host)
{
    State *st = static_cast<State *>(s);
    st->changes = {};
    dsp_init(st->dsp, host ? static_cast<float>(host->sample_rate) : 48000.0f);
    screen_init(st->screen, &st->dsp);
    for (uint32_t i = 0u; i < P_COUNT; ++i) {
        dsp_param(st->dsp, i, kParams[i].def);
        screen_set(st->screen, i, kParams[i].def);
    }
}

void reset(void *s)
{
    dsp_reset(static_cast<State *>(s)->dsp);
}

void set_param(void *s, uint32_t index, float value)
{
    State *st = static_cast<State *>(s);
    if (index < P_COUNT) {
        resona_parameter_publish(&st->changes, index, value);
        screen_set(st->screen, index, value);
    }
}

void process(void *s, const float *const *inputs, float *const *outputs, uint32_t frames)
{
    const float *in = inputs[0];
    float *out = outputs[0];
    State *st = static_cast<State *>(s);
    float values[12];
    const uint32_t pending = resona_parameter_consume(&st->changes, values);
    for (uint32_t i = 0u; i < P_COUNT; ++i) {
        if (pending & (1u << i)) {
            dsp_param(st->dsp, i, values[i]);
        }
    }
    dsp_process(st->dsp, in, out, frames);
}

void ui_draw(void *s, const resona_ui *ui)
{
    screen_draw(static_cast<const State *>(s)->screen, ui);
}

void on_event(void *s, const resona_event *e)
{
    State *st = static_cast<State *>(s);
    if (!e) return;
    const int changed = screen_event(st->screen, *e);
    if (changed >= 0 && changed < static_cast<int>(P_COUNT)) {
        resona_parameter_publish(&st->changes, static_cast<uint32_t>(changed),
                                 screen_value(st->screen, static_cast<uint32_t>(changed)));
    }
}

float get_param(const void *s, uint32_t index)
{
    const State *st = static_cast<const State *>(s);
    return index < static_cast<uint32_t>(P_COUNT) ? screen_value(st->screen, index) : 0.0f;
}

const resona_module kModule = {
    RESONA_MODULE_ABI, sizeof(resona_module),
    "org.itg.strobo-tuner-dsp", "ITG STROBO TUNER", "1.0.0",
    RESONA_LAYOUT_MONO, RESONA_RATE_48000,
    sizeof(State), P_COUNT, kParams, kParamExt,
    init, reset, set_param, process, ui_draw, on_event, get_param,
    nullptr, nullptr, 0u, nullptr,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_module *resona_module_get(void)
{
    return &kModule;
}
