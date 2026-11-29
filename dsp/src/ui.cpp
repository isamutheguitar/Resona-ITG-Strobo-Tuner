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
// ui.cpp: 320x172 RGB565 ITG STROBO TUNER standalone UI + Box App telemetry emitter.
//
//  SELECTOR  turn: REF PITCH (425.0 - 455.0 Hz, 0.5 Hz step)
//  CUSTOMIZE turn: PRESET    (0..5: EQUAL .. 7-STRING)
//  CUSTOMIZE click: MUTE / THRU toggle
#include "ui.h"
#include <resona/math.h>
#include <resona/ui.h>

namespace {

static constexpr float kPi = 3.14159265358979f;
static constexpr float kTwoPi = 6.28318530717959f;
static constexpr float kDegToRad = kPi / 180.0f;
static constexpr uint16_t kTelMagic = 0x5354u;

static constexpr uint16_t COL_BG = RESONA_RGB(8, 8, 8);  // 0x0841

struct Theme {
    const char *tag3;
    uint16_t active;
    uint16_t ghost;
};

static constexpr Theme kThemes[PRESET_COUNT] = {
    {"EQU", RESONA_RGB(255, 136, 0),   RESONA_RGB(38, 23, 7)},   // 0: EQUAL (Amber Orange)
    {"BFT", RESONA_RGB(255, 136, 0),   RESONA_RGB(38, 23, 7)},   // 1: BFTS OPEN
    {"B12", RESONA_RGB(255, 136, 0),   RESONA_RGB(38, 23, 7)},   // 2: BFTS 12F
    {"GTR", RESONA_RGB(116, 240, 0),   RESONA_RGB(21, 36, 7)},   // 3: SWEET GTR (Neon Green)
    {"BAS", RESONA_RGB(0, 196, 255),   RESONA_RGB(7, 31, 38)},   // 4: SWEET BASS (Cyan Blue)
    {"7ST", RESONA_RGB(255, 236, 0),   RESONA_RGB(38, 35, 7)},   // 5: 7-STRING (Vivid Yellow)
};

static const char *const kNoteNames[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

inline int32_t iroundf(float x)
{
    return static_cast<int32_t>(x + (x >= 0.0f ? 0.5f : -0.5f));
}

inline int32_t clampi(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void draw_arc_wedge(const resona_ui *ui, int32_t cx, int32_t cy,
                    float r_in, float r_out, float deg0, float deg1, uint16_t col)
{
    if (deg1 <= deg0 + 0.1f) return;
    const float a0 = deg0 * kDegToRad;
    const float a1 = deg1 * kDegToRad;
    const float c0 = resona_cosf(a0), s0 = resona_sinf(a0);
    const float c1 = resona_cosf(a1), s1 = resona_sinf(a1);
    const int16_t xy[8] = {
        static_cast<int16_t>(cx + iroundf(r_in * c0)),
        static_cast<int16_t>(cy + iroundf(r_in * s0)),
        static_cast<int16_t>(cx + iroundf(r_out * c0)),
        static_cast<int16_t>(cy + iroundf(r_out * s0)),
        static_cast<int16_t>(cx + iroundf(r_out * c1)),
        static_cast<int16_t>(cy + iroundf(r_out * s1)),
        static_cast<int16_t>(cx + iroundf(r_in * c1)),
        static_cast<int16_t>(cy + iroundf(r_in * s1)),
    };
    resona_ui_poly_fill(ui, xy, 4u, col);
}

void draw_c_arc_ring(const resona_ui *ui, int32_t cx, int32_t cy,
                     float r_in, float r_out, int periods, float duty_frac,
                     float phase_deg, uint16_t active_col, uint16_t ghost_col)
{
    static constexpr float kStartDeg = 126.0f;
    static constexpr float kSpanDeg = 190.0f;
    const float period = kSpanDeg / static_cast<float>(periods);
    const float duty = period * duty_frac;

    // Ghost background segments (~7-8 pieces across 190 deg)
    const int bg_steps = (periods <= 4) ? 6 : 8;
    const float bg_step = kSpanDeg / static_cast<float>(bg_steps);
    for (int i = 0; i < bg_steps; ++i) {
        draw_arc_wedge(ui, cx, cy, r_in, r_out,
                       kStartDeg + static_cast<float>(i) * bg_step,
                       kStartDeg + static_cast<float>(i + 1) * bg_step,
                       ghost_col);
    }

    // Wrap phase smoothly into [0, period)
    float p = phase_deg;
    while (p < 0.0f) p += period;
    while (p >= period) p -= period;

    for (int k = -1; k <= periods; ++k) {
        float s_alpha = static_cast<float>(k) * period + p;
        float e_alpha = s_alpha + duty;
        if (s_alpha < 0.0f) s_alpha = 0.0f;
        if (e_alpha > kSpanDeg) e_alpha = kSpanDeg;
        if (e_alpha > s_alpha + 0.2f) {
            draw_arc_wedge(ui, cx, cy, r_in, r_out,
                           kStartDeg + s_alpha, kStartDeg + e_alpha, active_col);
        }
    }
}

void fmt_cents(char *buf, float cents, bool active)
{
    if (!active) {
        buf[0] = '-'; buf[1] = '-'; buf[2] = '.'; buf[3] = '-'; buf[4] = 'C'; buf[5] = '\0';
        return;
    }
    int32_t t = iroundf(cents * 10.0f);
    if (t > 999) t = 999;
    if (t < -999) t = -999;
    int p = 0;
    if (t > 0) buf[p++] = '+';
    else if (t < 0) {
        buf[p++] = '-';
        t = -t;
    } else {
        buf[p++] = '+';
    }
    const int32_t whole = t / 10;
    const int32_t frac = t % 10;
    if (whole >= 10) buf[p++] = static_cast<char>('0' + (whole / 10));
    buf[p++] = static_cast<char>('0' + (whole % 10));
    buf[p++] = '.';
    buf[p++] = static_cast<char>('0' + frac);
    buf[p++] = 'C';
    buf[p] = '\0';
}

void fmt_ref_hz(char *buf, float hz)
{
    const int32_t tenths = iroundf(hz * 10.0f);
    const int32_t whole = tenths / 10;
    const int32_t frac = tenths % 10;
    int p = 0;
    buf[p++] = static_cast<char>('0' + (whole / 100) % 10);
    buf[p++] = static_cast<char>('0' + (whole / 10) % 10);
    buf[p++] = static_cast<char>('0' + (whole % 10));
    buf[p++] = '.';
    buf[p++] = static_cast<char>('0' + frac);
    buf[p] = '\0';
}

}  // namespace

void screen_init(Screen &s, const Dsp *dsp)
{
    s.dsp = dsp;
    for (uint32_t i = 0u; i < P_COUNT; ++i) {
        s.values[i] = kParams[i].def;
    }
}

void screen_set(Screen &s, uint32_t index, float value)
{
    if (index < P_COUNT) {
        s.values[index] = value;
    }
}

float screen_value(const Screen &s, uint32_t index)
{
    return index < P_COUNT ? s.values[index] : 0.0f;
}

int screen_event(Screen &s, const resona_event &e)
{
    if (e.input == RESONA_INPUT_SELECTOR && e.kind == RESONA_EVENT_TURN) {
        float next = s.values[P_REF_PITCH] + static_cast<float>(e.value) * 0.5f;
        if (next < kParams[P_REF_PITCH].min) next = kParams[P_REF_PITCH].min;
        if (next > kParams[P_REF_PITCH].max) next = kParams[P_REF_PITCH].max;
        s.values[P_REF_PITCH] = static_cast<float>(iroundf(next * 2.0f)) * 0.5f;
        return static_cast<int>(P_REF_PITCH);
    }
    if (e.input == RESONA_INPUT_CUSTOMIZE && e.kind == RESONA_EVENT_TURN) {
        int32_t idx = iroundf(s.values[P_PRESET]) + e.value;
        if (idx < 0) idx = 0;
        if (idx >= static_cast<int32_t>(PRESET_COUNT)) idx = static_cast<int32_t>(PRESET_COUNT) - 1;
        s.values[P_PRESET] = static_cast<float>(idx);
        return static_cast<int>(P_PRESET);
    }
    if (e.input == RESONA_INPUT_CUSTOMIZE && e.kind == RESONA_EVENT_CLICK) {
        s.values[P_MUTE] = s.values[P_MUTE] >= 0.5f ? 0.0f : 1.0f;
        return static_cast<int>(P_MUTE);
    }
    return -1;
}

void screen_draw(const Screen &s, const resona_ui *ui)
{
    if (!ui) return;

    TunerTelemetry tel{};
    if (s.dsp) {
        dsp_read_telemetry(*s.dsp, tel);
    } else {
        tel.muted = s.values[P_MUTE] >= 0.5f;
        tel.ref_pitch_hz = s.values[P_REF_PITCH];
        tel.preset = static_cast<uint32_t>(iroundf(s.values[P_PRESET]));
    }

    const bool muted = s.values[P_MUTE] >= 0.5f;
    const float ref_hz = s.values[P_REF_PITCH];
    const int32_t p_idx = clampi(iroundf(s.values[P_PRESET]), 0, static_cast<int32_t>(PRESET_COUNT) - 1);
    const Theme &th = kThemes[p_idx];

    ui->clear(ui->ctx, COL_BG);

    // 12 o'clock center lock marker triangle: (119,2), (129,2), (124,7)
    static constexpr int16_t tri[6] = {119, 2, 129, 2, 124, 7};
    resona_ui_poly_fill(ui, tri, 3u, th.active);

    // 4-inner / 7-outer Vernier C-Arc
    const float phase_deg = tel.phase_rad * (180.0f / kPi);
    draw_c_arc_ring(ui, 124, 86, 51.0f, 63.0f, 4, 0.54f, phase_deg, th.active, th.ghost);
    draw_c_arc_ring(ui, 124, 86, 66.0f, 78.0f, 7, 0.52f, phase_deg, th.active, th.ghost);

    // Note + Octave + [MUTE] under Note (White when within +/-0.5 cents)
    const bool in_tune = tel.active && (resona_fabsf(tel.cents) <= 0.5f);
    const uint16_t note_col = in_tune ? 0xFFFFu : th.active;
    if (tel.active && tel.note >= 0) {
        int32_t pc = tel.note % 12;
        if (pc < 0) pc += 12;
        const int32_t oct = (tel.note / 12) - 1;
        char letter[2] = {kNoteNames[pc][0], '\0'};
        const bool is_sharp = (kNoteNames[pc][1] == '#');
        char oct_buf[3] = {static_cast<char>('0' + clampi(oct, 0, 9)), '\0', '\0'};
        ui->text(ui->ctx, 111, 56, 6u, note_col, letter);
        ui->text(ui->ctx, 152, 48, 2u, is_sharp ? note_col : th.ghost, "#");
        ui->text(ui->ctx, 151, 90, 3u, note_col, oct_buf);
    } else {
        ui->text(ui->ctx, 111, 56, 6u, th.ghost, "-");
        ui->text(ui->ctx, 152, 48, 2u, th.ghost, "#");
        ui->text(ui->ctx, 151, 90, 3u, th.ghost, "0");
    }

    const uint16_t mute_col = muted ? th.active : th.ghost;
    resona_ui_frame(ui, 106, 122, 40, 16, 1, mute_col);
    ui->text(ui->ctx, 114, 126, 1u, mute_col, "MUTE");

    // Right column: compact OFFSET (~70%) + extra-large cents + compact CONCERT A (~70%)
    ui->text(ui->ctx, 250, 6, 1u, th.active, "OFFSET");
    ui->text(ui->ctx, 250, 16, 3u, th.active, th.tag3);

    char cent_buf[10];
    fmt_cents(cent_buf, tel.display_cents, tel.active);
    ui->text(ui->ctx, 210, 64, 3u, tel.active ? th.active : th.ghost, cent_buf);

    ui->text(ui->ctx, 246, 120, 1u, th.active, "CONCERT A");
    char ref_buf[10];
    fmt_ref_hz(ref_buf, ref_hz);
    ui->text(ui->ctx, 246, 132, 2u, th.active, ref_buf);
    ui->text(ui->ctx, 294, 150, 1u, th.active, "HZ");

    // 6-pixel telemetry footer at (0..5, 171) read by org.itg.strobo-tuner-box before full redraw
    const uint16_t w0 = kTelMagic;
    const uint16_t w1 = static_cast<uint16_t>((tel.active ? 1u : 0u) |
                                              ((static_cast<uint16_t>(tel.note) & 0xFFu) << 1));
    const uint16_t w2 = static_cast<uint16_t>(static_cast<int16_t>(clampi(iroundf(tel.cents * 100.0f), -9999, 9999)));
    const uint16_t w3 = static_cast<uint16_t>(static_cast<int16_t>(clampi(iroundf(tel.display_cents * 100.0f), -9999, 9999)));
    float ph = tel.phase_rad;
    while (ph < 0.0f) ph += kTwoPi;
    while (ph >= kTwoPi) ph -= kTwoPi;
    const uint16_t w4 = static_cast<uint16_t>(clampi(iroundf((ph / kTwoPi) * 65535.0f), 0, 65535));
    const uint16_t w5 = static_cast<uint16_t>(w0 ^ w1 ^ w2 ^ w3 ^ w4 ^ 0xA55Au);
    const uint16_t words[6] = {w0, w1, w2, w3, w4, w5};
    for (int i = 0; i < 6; ++i) {
        ui->rect(ui->ctx, i, 171, 1, 1, words[i]);
    }
}
