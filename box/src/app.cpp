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
// app.cpp: Dedicated Box App for ITG STROBO TUNER v0.6 (org.itg.strobo-tuner-box).
//          4x7 Vernier C-Arc Negative LCD UI paired with org.itg.strobo-tuner-dsp.
//
// Hardware Controls (2 Push-Encoders + optional external Footswitch):
//   SELECTOR  turn       : OFFSET preset (EQU, BFT, B12, GTR, BAS, 7ST) + theme color
//   SELECTOR  click      : Display mode toggle (NOTE: Note+Octave <-> STR: String Guide)
//   CUSTOMIZE turn       : Adjust CONCERT A (425.0-455.0 Hz, 0.5 Hz) or DROP (-6..+5)
//   CUSTOMIZE click      : MUTE / THRU toggle (also supported on EV_KEY >= 2)
//   CUSTOMIZE long press : Switch CUSTOMIZE target (CONCERT A <-> DROP)
#include <resona/math.h>
#include <resona/platform.h>
#include <resona/program.h>
#include <resona/rgb.h>
#include <resona/startup_helpers.h>
#include <resona/ui.h>
#include "itg_splash.h"

namespace {

static constexpr uint32_t kStoreMagic = 0x53544233u;  // 'STB3'
static constexpr uint16_t kStoreVersion = 3u;
static constexpr uint32_t kTimerPollMs = 150u;
static constexpr uint32_t kTimerPollId = 1u;
static constexpr uint16_t kTelMagic = 0x5354u;

static constexpr int32_t kScreenW = 320;
static constexpr int32_t kScreenH = 172;

// C-Arc geometry (Spec Section 3.1 & 6.1)
static constexpr int32_t kArcCx = 124;
static constexpr int32_t kArcCy = 86;
static constexpr int32_t kLutX0 = 46;
static constexpr int32_t kLutY0 = 8;
static constexpr int32_t kLutW = 140;  // x = 46 .. 185
static constexpr int32_t kLutH = 148;  // y = 8 .. 155
static constexpr uint32_t kArcLutCount = static_cast<uint32_t>(kLutW * kLutH);
static constexpr uint32_t kArcLutBytes = kArcLutCount * static_cast<uint32_t>(sizeof(uint16_t));

// 190 deg mapped to 28,000 fixed-point ticks -> inner period 7,000 (4x), outer period 4,000 (7x)
static constexpr int32_t kArcTicks = 28000;
static constexpr int32_t kInnerPeriodTicks = 7000;
static constexpr int32_t kInnerDutyTicks = 3780;  // 54%
static constexpr int32_t kOuterPeriodTicks = 4000;
static constexpr int32_t kOuterDutyTicks = 2080;  // 52%
static constexpr int32_t kInnerTagBase = 1;
static constexpr int32_t kOuterTagBase = 30001;
static constexpr float kDegToTicks = static_cast<float>(kArcTicks) / 190.0f;
static constexpr float kInitialThetaDeg = 1.23f;  // Align outer block under 12 o'clock triangle

enum DspParamIndex : uint32_t {
    P_MUTE = 0,
    P_REF_PITCH = 1,
    P_PRESET = 2,
};

enum PresetIndex : uint8_t {
    PRESET_EQUAL = 0,
    PRESET_BFTS_OPEN = 1,
    PRESET_BFTS_12F = 2,
    PRESET_SWEET_GTR = 3,
    PRESET_SWEET_BASS = 4,
    PRESET_7_STRING = 5,
    PRESET_COUNT = 6,
};

enum DisplayMode : uint8_t {
    MODE_NOTE = 0,
    MODE_STR = 1,
};

enum EditTarget : uint8_t {
    TARGET_CONCERT_A = 0,
    TARGET_DROP = 1,
};

enum LedState : uint8_t {
    LED_STANDBY_MUTE = 0,
    LED_STANDBY_THRU = 1,
    LED_FLAT = 2,
    LED_SHARP = 3,
    LED_TUNED = 4,
    LED_ERROR = 5,
};

struct TunerStore {
    uint32_t magic;
    uint16_t version;
    uint8_t muted;       // 0=THRU, 1=MUTE
    uint8_t preset;      // 0..5
    uint16_t ref_tenths; // 4250..4550 (step 5 = 0.5 Hz)
    int8_t drop_semi;    // -6..+5 semitones
    uint8_t str_mode;    // 0=NOTE, 1=STR
    uint8_t reserved[20];
};

struct PresetTheme {
    const char *tag3;
    uint16_t active_col;
    uint16_t ghost_col;
};

static constexpr uint16_t COL_BG    = RESONA_RGB(8, 8, 8);       // 0x0841
static constexpr uint16_t COL_WHITE = RESONA_RGB(255, 255, 255); // 0xFFFF

constexpr uint16_t make_ghost(uint8_t r, uint8_t g, uint8_t b)
{
    const uint8_t gr = static_cast<uint8_t>(8.0f * 0.88f + static_cast<float>(r) * 0.12f + 0.5f);
    const uint8_t gg = static_cast<uint8_t>(8.0f * 0.88f + static_cast<float>(g) * 0.12f + 0.5f);
    const uint8_t gb = static_cast<uint8_t>(8.0f * 0.88f + static_cast<float>(b) * 0.12f + 0.5f);
    return RESONA_RGB(gr, gg, gb);
}

static constexpr PresetTheme kThemes[PRESET_COUNT] = {
    {"EQU", 0xFC40u, make_ghost(255, 136, 0)},   // 0: Equal Temperament (Amber Orange)
    {"BFT", 0xFC40u, make_ghost(255, 136, 0)},   // 1: Buzz Feiten Open (Amber Orange)
    {"B12", 0xFC40u, make_ghost(255, 136, 0)},   // 2: Buzz Feiten 12F (Amber Orange)
    {"GTR", 0x7780u, make_ghost(116, 240, 0)},   // 3: Sweetened Guitar (Neon Green)
    {"BAS", 0x063Fu, make_ghost(0, 196, 255)},   // 4: Sweetened Bass (Cyan Blue)
    {"7ST", 0xFFE0u, make_ghost(255, 236, 0)},   // 5: 7-String (Vivid Yellow)
};

// 14-segment bitmask mapping:
//   0:A (top)  1:B (TR)  2:C (BR)  3:D (bot)  4:E (BL)  5:F (TL)
//   6:G1 (ML)  7:G2 (MR) 8:H (TL diag) 9:I (TC vert) 10:J (TR diag)
//   11:K (BL diag) 12:L (BC vert) 13:M (BR diag)
enum Seg14Bit : uint16_t {
    S14_A  = 1u << 0,
    S14_B  = 1u << 1,
    S14_C  = 1u << 2,
    S14_D  = 1u << 3,
    S14_E  = 1u << 4,
    S14_F  = 1u << 5,
    S14_G1 = 1u << 6,
    S14_G2 = 1u << 7,
    S14_H  = 1u << 8,
    S14_I  = 1u << 9,
    S14_J  = 1u << 10,
    S14_K  = 1u << 11,
    S14_L  = 1u << 12,
    S14_M  = 1u << 13,
};

// 7-segment bitmask mapping: 0:A 1:B 2:C 3:D 4:E 5:F 6:G
static constexpr uint8_t kSeg7Digits[10] = {
    0x3Fu,  // 0: A B C D E F
    0x06u,  // 1: B C
    0x5Bu,  // 2: A B D E G
    0x4Fu,  // 3: A B C D G
    0x66u,  // 4: B C F G
    0x6Du,  // 5: A C D F G
    0x7Du,  // 6: A C D E F G
    0x07u,  // 7: A B C
    0x7Fu,  // 8: A B C D E F G
    0x6Fu,  // 9: A B C D F G
};

// Pitch class -> {letter 7-seg mask, is_sharp}
struct NoteGlyphSpec {
    uint8_t seg7_mask;
    bool sharp;
};

// Letters: C(A D E F), d(B C D E G), E(A D E F G), F(A E F G), G(A C D E F G), A(A B C E F G), B(A B C D E F G)
static constexpr NoteGlyphSpec kNoteGlyphs[12] = {
    {0x39u, false},  // 0: C
    {0x39u, true},   // 1: C#
    {0x5Eu, false},  // 2: D (lowercase d on 7-seg)
    {0x5Eu, true},   // 3: D#
    {0x79u, false},  // 4: E
    {0x71u, false},  // 5: F
    {0x71u, true},   // 6: F#
    {0x7Du, false},  // 7: G
    {0x7Du, true},   // 8: G#
    {0x77u, false},  // 9: A
    {0x77u, true},   // 10: A#
    {0x7Fu, false},  // 11: B
};

struct Glyph5x7 {
    char ch;
    uint8_t cols[5];
};

// Minimal crisp 5x7 font (column-major LSB = top row) for labels, +0.0c, Hz
static constexpr Glyph5x7 kFont5x7[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00}},
    {'+', {0x08, 0x08, 0x3E, 0x08, 0x08}},
    {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
    {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
    {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
    {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
    {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
    {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
    {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
    {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}},
    {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}},
    {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
    {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}},
    {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
    {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
    {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
    {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
    {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}},
    {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
    {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
    {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
    {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
    {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
    {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
    {'c', {0x38, 0x44, 0x44, 0x44, 0x20}},
    {'z', {0x44, 0x64, 0x54, 0x4C, 0x44}},
};

struct AppState {
    const resona_platform *p;
    TunerStore store;
    uint16_t *arc_lut;

    bool rpk_found;
    bool rpk_ready;
    bool edit_pending;
    int edit_error;
    uint32_t rpk_entry;
    uint32_t edit_job_id;

    uint8_t edit_target;  // EditTarget
    uint8_t last_led_state;
    bool dirty;

    // Live strobe & hold state
    float theta_deg;
    bool has_held_note;
    int32_t held_midi;
    float held_disp_cents;
    bool tel_active;
    float tel_cents;
};

inline int32_t clampi(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int32_t iroundf(float x)
{
    return static_cast<int32_t>(x + (x >= 0.0f ? 0.5f : -0.5f));
}

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float fast_atan_unit(float z)
{
    const float z2 = z * z;
    return z * (0.99997726f + z2 * (-0.33262347f + z2 * (0.19354346f +
                z2 * (-0.11643287f + z2 * (0.05265332f - 0.01172120f * z2)))));
}

inline float fast_atan2f(float y, float x)
{
    static constexpr float kPi = 3.14159265358979f;
    static constexpr float kHalfPi = 1.57079632679490f;
    const float ax = resona_fabsf(x);
    const float ay = resona_fabsf(y);
    if (ax < 1e-18f && ay < 1e-18f) return 0.0f;
    float a = (ax >= ay) ? fast_atan_unit(ay / ax) : (kHalfPi - fast_atan_unit(ax / ay));
    if (x < 0.0f) a = kPi - a;
    return y < 0.0f ? -a : a;
}

inline float fast_tanhf_bounded(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

char to_upper_ascii(char c)
{
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

bool contains_icase(const char *hay, const char *needle)
{
    if (!hay || !needle || !*needle) return false;
    for (int i = 0; hay[i]; ++i) {
        int j = 0;
        while (needle[j] && hay[i + j] &&
               to_upper_ascii(hay[i + j]) == to_upper_ascii(needle[j])) {
            ++j;
        }
        if (!needle[j]) return true;
    }
    return false;
}

void build_arc_lut(AppState &s)
{
    s.arc_lut = static_cast<uint16_t *>(s.p->alloc(kArcLutBytes, 4u));
    if (!s.arc_lut) return;

    static constexpr float kRadToDeg = 180.0f / 3.14159265358979f;
    static constexpr float kRin2 = 50.5f * 50.5f;
    static constexpr float kRout1_2 = 63.5f * 63.5f;
    static constexpr float kRin2_2 = 65.5f * 65.5f;
    static constexpr float kRout2_2 = 78.5f * 78.5f;

    for (int32_t ly = 0; ly < kLutH; ++ly) {
        const float dy = static_cast<float>((kLutY0 + ly) - kArcCy);
        for (int32_t lx = 0; lx < kLutW; ++lx) {
            const float dx = static_cast<float>((kLutX0 + lx) - kArcCx);
            const float r2 = dx * dx + dy * dy;
            uint16_t cell = 0u;
            const bool in_inner = (r2 >= kRin2 && r2 <= kRout1_2);
            const bool in_outer = (!in_inner && r2 >= kRin2_2 && r2 <= kRout2_2);
            if (in_inner || in_outer) {
                float deg = fast_atan2f(dy, dx) * kRadToDeg;
                if (deg < 0.0f) deg += 360.0f;
                float alpha = deg - 126.0f;
                if (alpha < 0.0f) alpha += 360.0f;
                if (alpha >= 0.0f && alpha < 190.0f) {
                    const int32_t u = clampi(iroundf(alpha * kDegToTicks), 0, kArcTicks - 1);
                    cell = static_cast<uint16_t>((in_inner ? kInnerTagBase : kOuterTagBase) + u);
                }
            }
            s.arc_lut[ly * kLutW + lx] = cell;
        }
    }
}

void store_defaults(TunerStore &st)
{
    st.magic = kStoreMagic;
    st.version = kStoreVersion;
    st.muted = 0u;  // Default THRU so bypass signal passes cleanly at boot
    st.preset = PRESET_EQUAL;
    st.ref_tenths = 4400u;
    st.drop_semi = 0;
    st.str_mode = MODE_NOTE;
    for (unsigned i = 0u; i < sizeof(st.reserved); ++i) st.reserved[i] = 0u;
}

void store_load(AppState &s)
{
    TunerStore loaded{};
    if (s.p->app_store_read(0u, &loaded, sizeof(loaded)) == RESONA_OK &&
        loaded.magic == kStoreMagic &&
        loaded.version == kStoreVersion) {
        loaded.muted = loaded.muted ? 1u : 0u;
        loaded.preset = static_cast<uint8_t>(clampi(loaded.preset, 0, PRESET_COUNT - 1));
        int32_t rt = clampi(loaded.ref_tenths, 4250, 4550);
        rt = ((rt + 2) / 5) * 5;
        loaded.ref_tenths = static_cast<uint16_t>(rt);
        loaded.drop_semi = static_cast<int8_t>(clampi(loaded.drop_semi, -6, 5));
        loaded.str_mode = loaded.str_mode ? MODE_STR : MODE_NOTE;
        s.store = loaded;
        return;
    }
    store_defaults(s.store);
}

void store_save(AppState &s)
{
    s.store.magic = kStoreMagic;
    s.store.version = kStoreVersion;
    (void)s.p->app_store_write(0u, &s.store, sizeof(s.store));
}

void push_params_to_dsp(AppState &s)
{
    if (!s.rpk_ready) return;
    if (s.p->setting_set) {
        (void)s.p->setting_set(RESONA_SETTING_BYPASS, 0);
    }
    (void)s.p->program_enable(1u);
    (void)s.p->program_effect_enable(0u, 1u);
    (void)s.p->program_effect_param_set(0u, P_MUTE, static_cast<float>(s.store.muted));
    (void)s.p->program_effect_param_set(0u, P_REF_PITCH, static_cast<float>(s.store.ref_tenths) * 0.1f);
    (void)s.p->program_effect_param_set(0u, P_PRESET, static_cast<float>(s.store.preset));
}

void apply_led(AppState &s, uint8_t state, bool force)
{
    if (!force && state == s.last_led_state) return;
    s.last_led_state = state;

    resona_rgb_config cfg{};
    switch (state) {
        case LED_TUNED:
            cfg = resona_rgb_solid(168, 255, 40, 220);
            break;
        case LED_FLAT:
            cfg = resona_rgb_solid(255, 36, 36, 220);
            break;
        case LED_SHARP:
            cfg = resona_rgb_solid(40, 148, 255, 220);
            break;
        case LED_ERROR:
            cfg = resona_rgb_solid(255, 140, 0, 180);
            cfg.animation = RESONA_RGB_BLINK;
            cfg.period_ms = 600u;
            break;
        case LED_STANDBY_THRU:
            cfg = resona_rgb_solid(0, 190, 220, 55);
            break;
        case LED_STANDBY_MUTE:
        default:
            cfg = resona_rgb_solid(200, 32, 32, 55);
            break;
    }
    (void)s.p->rgb_set(&cfg);
}

void bind_tuner_rpk(AppState &s)
{
    s.rpk_ready = false;
    s.rpk_found = false;
    s.edit_error = RESONA_OK;

    resona_chain_view chain{};
    if (s.p->program_chain(&chain) == RESONA_OK &&
        chain.count == 1u &&
        chain.effects[0].source == RESONA_CHAIN_RPK &&
        contains_icase(chain.effects[0].name, "strobo")) {
        s.rpk_found = true;
        s.rpk_ready = true;
        s.edit_pending = false;
        push_params_to_dsp(s);
        s.dirty = true;
        return;
    }

    const int n = s.p->entry_count();
    for (int i = 0; i < n; ++i) {
        resona_entry_info en{};
        if (s.p->entry_info(static_cast<uint32_t>(i), &en) != RESONA_OK) continue;
        if (en.kind != RESONA_ENTRY_PACK) continue;
        en.name[sizeof(en.name) - 1u] = '\0';
        if (contains_icase(en.name, "strobo")) {
            s.rpk_found = true;
            s.rpk_entry = en.id;
            break;
        }
    }

    if (!s.rpk_found || s.edit_pending) {
        s.dirty = true;
        return;
    }

    resona_chain_edit edit{};
    edit.version = 1u;
    edit.size = sizeof(edit);
    edit.op = RESONA_CHAIN_SET;
    edit.source = RESONA_CHAIN_RPK;
    edit.entry = s.rpk_entry;
    const int rc = s.p->program_edit(&edit);
    if (rc > 0) {
        s.edit_pending = true;
        s.edit_job_id = static_cast<uint32_t>(rc);
        (void)s.p->timer_start(kTimerPollId, kTimerPollMs, 0u);
    } else if (rc < 0) {
        s.edit_error = rc;
    }
    s.dirty = true;
}

void poll_edit_job(AppState &s)
{
    if (!s.edit_pending) return;

    resona_program_job job{};
    job.version = 1u;
    job.size = sizeof(job);
    if (s.p->program_job(&job) != RESONA_OK) return;

    if (job.state == RESONA_PROGRAM_COMPLETE) {
        s.edit_pending = false;
        s.p->timer_stop(kTimerPollId);
        if (job.result == RESONA_OK) {
            bind_tuner_rpk(s);
        } else {
            s.edit_error = job.result;
            s.dirty = true;
        }
    } else if (job.state >= RESONA_PROGRAM_FAILED) {
        s.edit_pending = false;
        s.p->timer_stop(kTimerPollId);
        s.edit_error = job.result ? job.result : RESONA_ERR_STATE;
        s.dirty = true;
    }
}

// Decode 6-pixel telemetry footer written at (0..5, 171) by org.itg.strobo-tuner-dsp
bool decode_dsp_telemetry(AppState &s, const uint16_t *px, uint32_t stride)
{
    if (!px || stride < 320u) return false;
    const uint16_t *row = px + 171u * stride;
    const uint16_t w0 = row[0];
    if (w0 != kTelMagic) return false;
    const uint16_t w1 = row[1];
    const uint16_t w2 = row[2];
    const uint16_t w3 = row[3];
    const uint16_t w4 = row[4];
    const uint16_t w5 = row[5];
    if (w5 != static_cast<uint16_t>(w0 ^ w1 ^ w2 ^ w3 ^ w4 ^ 0xA55Au)) return false;

    const bool active = (w1 & 1u) != 0u;
    const int32_t note = static_cast<int32_t>((w1 >> 1) & 0xFFu);
    const float cents = static_cast<float>(static_cast<int16_t>(w2)) * 0.01f;
    const float disp_cents = static_cast<float>(static_cast<int16_t>(w3)) * 0.01f;

    s.tel_active = active;
    s.tel_cents = cents;
    if (active && note >= 12 && note <= 108) {
        s.has_held_note = true;
        s.held_midi = note;
        s.held_disp_cents = disp_cents;
    }
    return true;
}

// ---- Low-level direct RGB565 pixel primitives ----

void clear_px(uint16_t *px, uint32_t stride, uint16_t col)
{
    for (int32_t y = 0; y < kScreenH; ++y) {
        uint16_t *row = px + static_cast<uint32_t>(y) * stride;
        for (int32_t x = 0; x < kScreenW; ++x) {
            row[x] = col;
        }
    }
}

void fill_rect_px(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t col)
{
    int32_t x0 = x < 0 ? 0 : x;
    int32_t y0 = y < 0 ? 0 : y;
    int32_t x1 = (x + w > kScreenW) ? kScreenW : (x + w);
    int32_t y1 = (y + h > kScreenH) ? kScreenH : (y + h);
    if (x0 >= x1 || y0 >= y1) return;
    for (int32_t py = y0; py < y1; ++py) {
        uint16_t *row = px + static_cast<uint32_t>(py) * stride;
        for (int32_t px_i = x0; px_i < x1; ++px_i) {
            row[px_i] = col;
        }
    }
}

void frame_rect_px(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t w, int32_t h, int32_t t, uint16_t col)
{
    fill_rect_px(px, stride, x, y, w, t, col);
    fill_rect_px(px, stride, x, y + h - t, w, t, col);
    fill_rect_px(px, stride, x, y, t, h, col);
    fill_rect_px(px, stride, x + w - t, y, t, h, col);
}

void draw_thick_line_px(uint16_t *px, uint32_t stride, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t r, uint16_t col)
{
    const int32_t dx = x1 >= x0 ? (x1 - x0) : (x0 - x1);
    const int32_t sx = x0 < x1 ? 1 : -1;
    const int32_t dy = y1 >= y0 ? -(y1 - y0) : -(y0 - y1);
    const int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = dx + dy;
    const int32_t d = 2 * r + 1;
    for (;;) {
        fill_rect_px(px, stride, x0 - r, y0 - r, d, d, col);
        if (x0 == x1 && y0 == y1) break;
        const int32_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_glyph5x7(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t scale, uint16_t col, char c)
{
    const uint8_t *cols = kFont5x7[0].cols;
    for (unsigned i = 0u; i < sizeof(kFont5x7) / sizeof(kFont5x7[0]); ++i) {
        if (kFont5x7[i].ch == c) {
            cols = kFont5x7[i].cols;
            break;
        }
    }
    for (int cx = 0; cx < 5; ++cx) {
        const uint8_t bits = cols[cx];
        for (int cy = 0; cy < 7; ++cy) {
            if (bits & (1u << cy)) {
                fill_rect_px(px, stride, x + cx * scale, y + cy * scale, scale, scale, col);
            }
        }
    }
}

void draw_text5x7(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t scale, uint16_t col, const char *s)
{
    int32_t cx = x;
    for (int i = 0; s[i]; ++i) {
        draw_glyph5x7(px, stride, cx, y, scale, col, s[i]);
        cx += 6 * scale;
    }
}

// ---- Segment & Symbol Renderers ----

// Large Peterson-style 7-segment Note glyph (x=108..144, y=48..111, w=36, h=64, t=7, 1px split g)
void draw_large_note_seg7(uint16_t *px, uint32_t stride, int32_t x, int32_t y,
                          uint8_t mask, uint16_t active_col, uint16_t ghost_col)
{
    static constexpr int32_t W = 36;
    static constexpr int32_t H = 64;
    static constexpr int32_t T = 7;
    static constexpr int32_t M = H / 2;  // 32

    // Draw inactive segments first, then active segments cleanly on top
    for (int pass = 0; pass < 2; ++pass) {
        const bool draw_lit = (pass == 1);
        const uint16_t col = draw_lit ? active_col : ghost_col;

        // A: top horizontal with rounded top-left/top-right outer corners
        if (((mask & (1u << 0)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x + 2, y, W - 4, 2, col);
            fill_rect_px(px, stride, x + 1, y + 2, W - 2, 2, col);
            fill_rect_px(px, stride, x + 2, y + 4, W - 4, T - 4, col);
        }
        // D: bottom horizontal with rounded bottom-left/bottom-right outer corners
        if (((mask & (1u << 3)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x + 2, y + H - T, W - 4, T - 4, col);
            fill_rect_px(px, stride, x + 1, y + H - 4, W - 2, 2, col);
            fill_rect_px(px, stride, x + 2, y + H - 2, W - 4, 2, col);
        }
        // F: upper-left vertical
        if (((mask & (1u << 5)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x, y + T + 1, T, M - T - 5, col);
            fill_rect_px(px, stride, x + 1, y + T, T - 2, 1, col);
            fill_rect_px(px, stride, x + 1, y + M - 4, T - 2, 1, col);
        }
        // B: upper-right vertical
        if (((mask & (1u << 1)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x + W - T, y + T + 1, T, M - T - 5, col);
            fill_rect_px(px, stride, x + W - T + 1, y + T, T - 2, 1, col);
            fill_rect_px(px, stride, x + W - T + 1, y + M - 4, T - 2, 1, col);
        }
        // E: lower-left vertical
        if (((mask & (1u << 4)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x, y + M + 4, T, H - T - M - 5, col);
            fill_rect_px(px, stride, x + 1, y + M + 3, T - 2, 1, col);
            fill_rect_px(px, stride, x + 1, y + H - T - 1, T - 2, 1, col);
        }
        // C: lower-right vertical
        if (((mask & (1u << 2)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x + W - T, y + M + 4, T, H - T - M - 5, col);
            fill_rect_px(px, stride, x + W - T + 1, y + M + 3, T - 2, 1, col);
            fill_rect_px(px, stride, x + W - T + 1, y + H - T - 1, T - 2, 1, col);
        }
        // G: signature dual-slit horizontal middle bar (3px top + 1px gap + 3px bot)
        if (((mask & (1u << 6)) != 0u) == draw_lit) {
            fill_rect_px(px, stride, x + T, y + M - 3, W - 2 * T, 2, col);
            fill_rect_px(px, stride, x + 3, y + M - 1, W - 6, 1, col);
            fill_rect_px(px, stride, x + 3, y + M + 1, W - 6, 1, col);
            fill_rect_px(px, stride, x + T, y + M + 2, W - 2 * T, 2, col);
        }
    }
}

// Generic 7-segment display parameterized by thickness t
void draw_seg7_box(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t w, int32_t h,
                   int32_t t, uint8_t mask, uint16_t active_col, uint16_t ghost_col)
{
    const int32_t mid = h / 2;
    const int32_t g_top = mid - (t / 2);

    for (int pass = 0; pass < 2; ++pass) {
        const bool draw_lit = (pass == 1);
        const uint16_t col = draw_lit ? active_col : ghost_col;

        // A: top
        if (((mask & (1u << 0)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + t, y, w - 2 * t, t, col);
        // D: bottom
        if (((mask & (1u << 3)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + t, y + h - t, w - 2 * t, t, col);
        // G: middle
        if (((mask & (1u << 6)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + t, y + g_top, w - 2 * t, t, col);
        // F: top-left
        if (((mask & (1u << 5)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x, y + t, t, g_top - t - 1, col);
        // B: top-right
        if (((mask & (1u << 1)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + w - t, y + t, t, g_top - t - 1, col);
        // E: bot-left
        if (((mask & (1u << 4)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x, y + g_top + t + 1, t, h - g_top - 2 * t - 1, col);
        // C: bot-right
        if (((mask & (1u << 2)) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + w - t, y + g_top + t + 1, t, h - g_top - 2 * t - 1, col);
    }
}

uint16_t seg14_mask_for_char(char c)
{
    switch (c) {
        case 'E': return S14_A | S14_D | S14_E | S14_F | S14_G1 | S14_G2;
        case 'Q': return S14_A | S14_B | S14_C | S14_D | S14_E | S14_F | S14_M;
        case 'U': return S14_B | S14_C | S14_D | S14_E | S14_F;
        case 'B': return S14_A | S14_B | S14_C | S14_D | S14_G2 | S14_I | S14_L;
        case 'F': return S14_A | S14_E | S14_F | S14_G1 | S14_G2;
        case 'T': return S14_A | S14_I | S14_L;
        case '1': return S14_B | S14_C;
        case '2': return S14_A | S14_B | S14_G1 | S14_G2 | S14_E | S14_D;
        case 'G': return S14_A | S14_C | S14_D | S14_E | S14_F | S14_G2;
        case 'R': return S14_A | S14_B | S14_E | S14_F | S14_G1 | S14_G2 | S14_M;
        case 'A': return S14_A | S14_B | S14_C | S14_E | S14_F | S14_G1 | S14_G2;
        case 'S': return S14_A | S14_C | S14_D | S14_F | S14_G1 | S14_G2;
        case '7': return S14_A | S14_J | S14_K;
        default:  return 0u;
    }
}

// Compact ~70% 14-segment character (15 x 22 px, stroke 2 px) for OFFSET readout
void draw_seg14_char(uint16_t *px, uint32_t stride, int32_t x, int32_t y, char c,
                     uint16_t active_col, uint16_t ghost_col)
{
    static constexpr int32_t W = 15;
    static constexpr int32_t H = 22;
    static constexpr int32_t T = 2;
    const int32_t mx = x + W / 2;
    const int32_t my = y + H / 2;
    const uint16_t mask = seg14_mask_for_char(c);

    // Pass 0 draws ghost segments, Pass 1 draws active segments on top
    for (int pass = 0; pass < 2; ++pass) {
        const bool draw_lit = (pass == 1);
        const uint16_t col = draw_lit ? active_col : ghost_col;

        // Diagonals (2px crisp weight matching T=2 straights)
        if (((mask & S14_H) != 0u) == draw_lit) {
            draw_thick_line_px(px, stride, x + 3, y + 3, mx - 2, my - 2, 0, col);
            draw_thick_line_px(px, stride, x + 3, y + 4, mx - 3, my - 2, 0, col);
        }
        if (((mask & S14_J) != 0u) == draw_lit) {
            draw_thick_line_px(px, stride, x + W - 4, y + 3, mx + 2, my - 2, 0, col);
            draw_thick_line_px(px, stride, x + W - 4, y + 4, mx + 3, my - 2, 0, col);
        }
        if (((mask & S14_K) != 0u) == draw_lit) {
            draw_thick_line_px(px, stride, x + 3, y + H - 4, mx - 2, my + 2, 0, col);
            draw_thick_line_px(px, stride, x + 3, y + H - 5, mx - 3, my + 2, 0, col);
        }
        if (((mask & S14_M) != 0u) == draw_lit) {
            draw_thick_line_px(px, stride, x + W - 4, y + H - 4, mx + 2, my + 2, 0, col);
            draw_thick_line_px(px, stride, x + W - 4, y + H - 5, mx + 3, my + 2, 0, col);
        }

        // Inner verticals
        if (((mask & S14_I) != 0u) == draw_lit)
            fill_rect_px(px, stride, mx - 1, y + T + 1, T, (H / 2) - T - 2, col);
        if (((mask & S14_L) != 0u) == draw_lit)
            fill_rect_px(px, stride, mx - 1, my + 1, T, (H / 2) - T - 2, col);

        // Middle horizontals
        if (((mask & S14_G1) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + T + 1, my - 1, (W / 2) - T - 2, T, col);
        if (((mask & S14_G2) != 0u) == draw_lit)
            fill_rect_px(px, stride, mx + 1, my - 1, (W / 2) - T - 1, T, col);

        // Outer horizontals
        if (((mask & S14_A) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + 2, y, W - 4, T, col);
        if (((mask & S14_D) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + 2, y + H - T, W - 4, T, col);

        // Outer verticals
        if (((mask & S14_F) != 0u) == draw_lit)
            fill_rect_px(px, stride, x, y + T + 1, T, (H / 2) - T - 2, col);
        if (((mask & S14_B) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + W - T, y + T + 1, T, (H / 2) - T - 2, col);
        if (((mask & S14_E) != 0u) == draw_lit)
            fill_rect_px(px, stride, x, my + 1, T, (H / 2) - T - 2, col);
        if (((mask & S14_C) != 0u) == draw_lit)
            fill_rect_px(px, stride, x + W - T, my + 1, T, (H / 2) - T - 2, col);
    }
}

void draw_sharp_icon(uint16_t *px, uint32_t stride, int32_t x, int32_t y, uint16_t col)
{
    // x=152..166, y=52..72 (15 x 21 px)
    draw_thick_line_px(px, stride, x + 5, y + 1, x + 3, y + 19, 1, col);
    draw_thick_line_px(px, stride, x + 11, y + 1, x + 9, y + 19, 1, col);
    fill_rect_px(px, stride, x + 1, y + 6, 13, 2, col);
    fill_rect_px(px, stride, x, y + 13, 13, 2, col);
}

void draw_flat_icon(uint16_t *px, uint32_t stride, int32_t x, int32_t y, uint16_t col)
{
    // x=154..161, y=80..91 (8 x 12 px)
    fill_rect_px(px, stride, x, y, 2, 12, col);
    fill_rect_px(px, stride, x + 2, y + 5, 4, 2, col);
    fill_rect_px(px, stride, x + 5, y + 6, 2, 4, col);
    fill_rect_px(px, stride, x + 2, y + 10, 4, 2, col);
}

int32_t closest_string_num(int32_t midi_note, uint8_t preset)
{
    // Standard guitar / bass / 7-string open note targets -> string 1..N
    static constexpr int32_t kGtr6[6]  = {64, 59, 55, 50, 45, 40};       // 1..6: E4 B3 G3 D3 A2 E2
    static constexpr int32_t kGtr7[7]  = {64, 59, 55, 50, 45, 40, 35};   // 1..7: +B1
    static constexpr int32_t kBass4[4] = {43, 38, 33, 28};               // 1..4: G2 D2 A1 E1

    const int32_t *tbl = kGtr6;
    int32_t count = 6;
    if (preset == PRESET_SWEET_BASS && midi_note <= 47) {
        tbl = kBass4;
        count = 4;
    } else if (preset == PRESET_7_STRING) {
        tbl = kGtr7;
        count = 7;
    }

    int32_t best_s = 1;
    int32_t best_d = 999;
    for (int32_t i = 0; i < count; ++i) {
        const int32_t d = midi_note >= tbl[i] ? (midi_note - tbl[i]) : (tbl[i] - midi_note);
        if (d < best_d) {
            best_d = d;
            best_s = i + 1;
        }
    }
    return best_s;
}

void draw_sign_px(uint16_t *px, uint32_t stride, int32_t x, int32_t y, bool plus, uint16_t col)
{
    // 15 x 15 px +/- symbol centered vertically at y+7 (stroke 4 px)
    fill_rect_px(px, stride, x, y + 5, 15, 4, col);
    if (plus) {
        fill_rect_px(px, stride, x + 5, y, 4, 15, col);
    }
}

void draw_large_c_unit(uint16_t *px, uint32_t stride, int32_t x, int32_t y, uint16_t col)
{
    // 15 x 24 px bold LCD lowercase 'c' (D, E, G segments, stroke 4 px)
    fill_rect_px(px, stride, x + 2, y, 12, 4, col);
    fill_rect_px(px, stride, x, y + 2, 4, 20, col);
    fill_rect_px(px, stride, x + 2, y + 20, 12, 4, col);
}

void draw_large_cents(uint16_t *px, uint32_t stride, float disp_cents, bool active_note,
                      uint16_t active_col, uint16_t ghost_col)
{
    // Right middle hero cent display: y=46..107 (height 62 px), x=202..313
    static constexpr int32_t kSignX = 202;
    static constexpr int32_t kSignY = 70;
    static constexpr int32_t kD0X = 221;
    static constexpr int32_t kDotX = 255;
    static constexpr int32_t kD1X = 264;
    static constexpr int32_t kUnitX = 299;
    static constexpr int32_t kTopY = 47;
    static constexpr int32_t kDigW = 31;
    static constexpr int32_t kDigH = 60;
    static constexpr int32_t kDigT = 5;

    if (!active_note) {
        draw_sign_px(px, stride, kSignX, kSignY, false, ghost_col);
        draw_seg7_box(px, stride, kD0X, kTopY, kDigW, kDigH, kDigT, 0x40u, ghost_col, ghost_col);
        fill_rect_px(px, stride, kDotX, kTopY + kDigH - 6, 6, 6, ghost_col);
        draw_seg7_box(px, stride, kD1X, kTopY, kDigW, kDigH, kDigT, 0x40u, ghost_col, ghost_col);
        draw_large_c_unit(px, stride, kUnitX, kTopY + kDigH - 24, ghost_col);
        return;
    }

    int32_t tenths = iroundf(disp_cents * 10.0f);
    const bool neg = (tenths < 0);
    if (neg) tenths = -tenths;

    draw_sign_px(px, stride, kSignX, kSignY, !neg, active_col);

    if (tenths <= 99) {
        const int32_t ones = tenths / 10;
        const int32_t frac = tenths % 10;
        draw_seg7_box(px, stride, kD0X, kTopY, kDigW, kDigH, kDigT, kSeg7Digits[ones], active_col, ghost_col);
        fill_rect_px(px, stride, kDotX, kTopY + kDigH - 6, 6, 6, active_col);
        draw_seg7_box(px, stride, kD1X, kTopY, kDigW, kDigH, kDigT, kSeg7Digits[frac], active_col, ghost_col);
        draw_large_c_unit(px, stride, kUnitX, kTopY + kDigH - 24, active_col);
    } else {
        int32_t whole = clampi((tenths + 5) / 10, 10, 99);
        draw_seg7_box(px, stride, kD0X, kTopY, kDigW, kDigH, kDigT, kSeg7Digits[whole / 10], active_col, ghost_col);
        fill_rect_px(px, stride, kDotX, kTopY + kDigH - 6, 6, 6, ghost_col);
        draw_seg7_box(px, stride, kD0X + kDigW + 6, kTopY, kDigW, kDigH, kDigT, kSeg7Digits[whole % 10], active_col, ghost_col);
        draw_large_c_unit(px, stride, kUnitX, kTopY + kDigH - 24, active_col);
    }
}

void render_screen(AppState &s, uint16_t *px, uint32_t stride)
{
    const PresetTheme &th = kThemes[s.store.preset];
    const uint16_t active = th.active_col;
    const uint16_t ghost = th.ghost_col;

    clear_px(px, stride, COL_BG);

    // 1. Reference lock triangle marker (12 o'clock): (119,2), (129,2), (124,7)
    for (int32_t dy = 0; dy <= 5; ++dy) {
        fill_rect_px(px, stride, 119 + dy, 2 + dy, 11 - 2 * dy, 1, active);
    }

    // 2. 4-inner / 7-outer Vernier C-Arc using precomputed LUT
    if (s.arc_lut) {
        int32_t theta_u = iroundf(s.theta_deg * kDegToTicks);
        theta_u %= kArcTicks;
        if (theta_u < 0) theta_u += kArcTicks;
        const int32_t th_in = theta_u % kInnerPeriodTicks;
        const int32_t th_out = theta_u % kOuterPeriodTicks;

        for (int32_t ly = 0; ly < kLutH; ++ly) {
            uint16_t *dst = px + static_cast<uint32_t>(kLutY0 + ly) * stride + kLutX0;
            const uint16_t *lrow = s.arc_lut + ly * kLutW;
            for (int32_t lx = 0; lx < kLutW; ++lx) {
                const uint16_t v = lrow[lx];
                if (v == 0u) continue;
                if (v < static_cast<uint16_t>(kOuterTagBase)) {
                    int32_t d = (static_cast<int32_t>(v - kInnerTagBase) + kInnerPeriodTicks - th_in) % kInnerPeriodTicks;
                    dst[lx] = (d < kInnerDutyTicks) ? active : ghost;
                } else {
                    int32_t d = (static_cast<int32_t>(v - kOuterTagBase) + kOuterPeriodTicks - th_out) % kOuterPeriodTicks;
                    dst[lx] = (d < kOuterDutyTicks) ? active : ghost;
                }
            }
        }
    }

    // 3. Left inside pocket: DROP indicator (shifted clear of r_in=51 inner ring)
    const bool drop_lit = (s.store.drop_semi != 0);
    const bool drop_editing = (s.edit_target == TARGET_DROP);
    draw_text5x7(px, stride, 82, 58, 1, (drop_lit || drop_editing) ? active : ghost, "DROP");
    if (drop_editing) {
        fill_rect_px(px, stride, 82, 66, 23, 1, active);
    }
    const int32_t drop_abs = s.store.drop_semi < 0 ? -s.store.drop_semi : s.store.drop_semi;
    if (s.store.drop_semi < 0) {
        fill_rect_px(px, stride, 77, 81, 5, 2, active);
    } else if (s.store.drop_semi > 0) {
        fill_rect_px(px, stride, 77, 81, 5, 2, active);
        fill_rect_px(px, stride, 79, 79, 2, 6, active);
    }
    draw_seg7_box(px, stride, 85, 69, 15, 26, 3,
                  kSeg7Digits[clampi(drop_abs, 0, 9)],
                  drop_lit ? active : ghost, ghost);

    // 4. Center Main Note + #/b + Octave/String (turns WHITE when within +/-0.5 cents)
    uint8_t note_mask = 0u;
    bool sharp = false;
    uint8_t oct_mask = 0u;
    if (s.has_held_note) {
        const int32_t disp_midi = s.held_midi - static_cast<int32_t>(s.store.drop_semi);
        int32_t pc = disp_midi % 12;
        if (pc < 0) pc += 12;
        note_mask = kNoteGlyphs[pc].seg7_mask;
        sharp = kNoteGlyphs[pc].sharp;
        const int32_t oct_val = (s.store.str_mode == MODE_STR)
                              ? closest_string_num(disp_midi, s.store.preset)
                              : clampi((disp_midi / 12) - 1, 0, 9);
        oct_mask = kSeg7Digits[clampi(oct_val, 0, 9)];
    }

    const bool in_tune = (s.tel_active && resona_fabsf(s.tel_cents) <= 0.5f);
    const uint16_t note_col = in_tune ? COL_WHITE : active;
    draw_large_note_seg7(px, stride, 108, 48, note_mask, note_col, ghost);
    draw_sharp_icon(px, stride, 152, 48, sharp ? note_col : ghost);
    draw_flat_icon(px, stride, 154, 74, ghost);
    draw_seg7_box(px, stride, 151, 89, 14, 23, 3, oct_mask,
                  s.has_held_note ? note_col : ghost, ghost);
    if (s.store.str_mode == MODE_STR) {
        draw_text5x7(px, stride, 149, 115, 1, note_col, "STR");
    }

    // 4b. [MUTE] badge placed cleanly below Note (x=106..146, y=120..136)
    const uint16_t mute_col = s.store.muted ? active : ghost;
    frame_rect_px(px, stride, 106, 120, 40, 16, 1, mute_col);
    draw_text5x7(px, stride, 115, 125, 1, mute_col, "MUTE");

    // 5. Right Top: Compact (~70%) OFFSET + 3x 14-segment preset name (x=254..307, y=6..37)
    draw_text5x7(px, stride, 254, 6, 1, active, "OFFSET");
    draw_seg14_char(px, stride, 254, 15, th.tag3[0], active, ghost);
    draw_seg14_char(px, stride, 273, 15, th.tag3[1], active, ghost);
    draw_seg14_char(px, stride, 292, 15, th.tag3[2], active, ghost);

    // 6. Right Middle: Extra-Large high-visibility 7-segment cent readout (y=47..107)
    draw_large_cents(px, stride, s.held_disp_cents, s.has_held_note, active, ghost);

    // 7. Right Bottom: Compact (~70%) CONCERT A + 440.0 + Hz (x=249..307, y=122..163)
    draw_text5x7(px, stride, 249, 122, 1, active, "CONCERT A");
    const int32_t whole = s.store.ref_tenths / 10;
    const int32_t frac = s.store.ref_tenths % 10;
    draw_seg7_box(px, stride, 249, 131, 11, 22, 2, kSeg7Digits[(whole / 100) % 10], active, ghost);
    draw_seg7_box(px, stride, 263, 131, 11, 22, 2, kSeg7Digits[(whole / 10) % 10], active, ghost);
    draw_seg7_box(px, stride, 277, 131, 11, 22, 2, kSeg7Digits[whole % 10], active, ghost);
    fill_rect_px(px, stride, 290, 151, 2, 2, active);
    draw_seg7_box(px, stride, 294, 131, 11, 22, 2, kSeg7Digits[frac], active, ghost);
    draw_text5x7(px, stride, 294, 156, 1, active, "Hz");

    // 8. Non-intrusive DSP setup status only if pack missing/failing on hardware
    if (s.edit_error != RESONA_OK) {
        draw_text5x7(px, stride, 8, 160, 1, active, "DSP ERR");
    } else if (s.edit_pending) {
        draw_text5x7(px, stride, 8, 160, 1, active, "LOADING");
    } else if (!s.rpk_found) {
        draw_text5x7(px, stride, 8, 160, 1, ghost, "NO DSP");
    }
}

int init(void *state, const resona_platform *platform)
{
    AppState *s = static_cast<AppState *>(state);
    s->p = platform;
    const int splash = resona_startup_splash_apply(platform, kItgSplash, sizeof kItgSplash);
    if (splash < 0 && splash != RESONA_ERR_UNSUPPORTED && platform && platform->log) {
        platform->log("ITG Splash: boot animation could not be saved");
    }
    s->last_led_state = 255u;
    s->theta_deg = kInitialThetaDeg;
    s->edit_target = TARGET_CONCERT_A;
    store_load(*s);
    build_arc_lut(*s);
    apply_led(*s, s->store.muted ? LED_STANDBY_MUTE : LED_STANDBY_THRU, true);
    bind_tuner_rpk(*s);
    s->dirty = true;
    return 0;
}

void event(void *state, const resona_app_event *ev)
{
    AppState *s = static_cast<AppState *>(state);
    if (!ev) return;

    switch (ev->kind) {
        case RESONA_APP_EV_INPUT: {
            const resona_event &in = ev->u.input;
            if (in.input == RESONA_INPUT_SELECTOR) {
                if (in.kind == RESONA_EVENT_TURN) {
                    int32_t next = static_cast<int32_t>(s->store.preset) + in.value;
                    next = clampi(next, 0, PRESET_COUNT - 1);
                    if (static_cast<uint8_t>(next) != s->store.preset) {
                        s->store.preset = static_cast<uint8_t>(next);
                        store_save(*s);
                        push_params_to_dsp(*s);
                        s->dirty = true;
                    }
                } else if (in.kind == RESONA_EVENT_CLICK) {
                    s->store.str_mode = (s->store.str_mode == MODE_STR) ? MODE_NOTE : MODE_STR;
                    store_save(*s);
                    s->dirty = true;
                }
            } else if (in.input == RESONA_INPUT_CUSTOMIZE) {
                if (in.kind == RESONA_EVENT_TURN) {
                    if (s->edit_target == TARGET_CONCERT_A) {
                        int32_t next = static_cast<int32_t>(s->store.ref_tenths) + in.value * 5;
                        next = clampi(next, 4250, 4550);
                        if (static_cast<uint16_t>(next) != s->store.ref_tenths) {
                            s->store.ref_tenths = static_cast<uint16_t>(next);
                            store_save(*s);
                            push_params_to_dsp(*s);
                            s->dirty = true;
                        }
                    } else {
                        int32_t next = static_cast<int32_t>(s->store.drop_semi) + in.value;
                        next = clampi(next, -6, 5);
                        if (static_cast<int8_t>(next) != s->store.drop_semi) {
                            s->store.drop_semi = static_cast<int8_t>(next);
                            store_save(*s);
                            s->dirty = true;
                        }
                    }
                } else if (in.kind == RESONA_EVENT_CLICK) {
                    s->store.muted = s->store.muted ? 0u : 1u;
                    store_save(*s);
                    push_params_to_dsp(*s);
                    s->dirty = true;
                } else if (in.kind == RESONA_EVENT_LONG) {
                    s->edit_target = (s->edit_target == TARGET_DROP) ? TARGET_CONCERT_A : TARGET_DROP;
                    s->dirty = true;
                }
            }
            break;
        }
        case RESONA_APP_EV_KEY: {
            // Footswitch click toggles MUTE / THRU
            if (ev->u.key.key >= 2u && ev->u.key.down != 0u) {
                s->store.muted = s->store.muted ? 0u : 1u;
                store_save(*s);
                push_params_to_dsp(*s);
                s->dirty = true;
            }
            break;
        }
        case RESONA_APP_EV_MIDI: {
            if (ev->u.midi.len >= 3u && ev->u.midi.data) {
                const uint8_t st = ev->u.midi.data[0] & 0xF0u;
                if (st == 0xB0u) {
                    const uint8_t cc = ev->u.midi.data[1];
                    const uint8_t val = ev->u.midi.data[2];
                    if (cc == 80u) {
                        s->store.muted = val >= 64u ? 1u : 0u;
                        store_save(*s);
                        push_params_to_dsp(*s);
                        s->dirty = true;
                    } else if (cc == 81u) {
                        uint8_t p = static_cast<uint8_t>((static_cast<uint32_t>(val) * (PRESET_COUNT - 1) + 63u) / 127u);
                        s->store.preset = p < PRESET_COUNT ? p : (PRESET_COUNT - 1u);
                        store_save(*s);
                        push_params_to_dsp(*s);
                        s->dirty = true;
                    } else if (cc == 82u) {
                        int32_t tenths = 4250 + static_cast<int32_t>((static_cast<uint32_t>(val) * 300u + 63u) / 127u);
                        tenths = clampi(((tenths + 2) / 5) * 5, 4250, 4550);
                        s->store.ref_tenths = static_cast<uint16_t>(tenths);
                        store_save(*s);
                        push_params_to_dsp(*s);
                        s->dirty = true;
                    }
                }
            }
            break;
        }
        case RESONA_APP_EV_TIMER: {
            if (ev->u.timer.id == kTimerPollId) {
                poll_edit_job(*s);
            }
            break;
        }
        case RESONA_APP_EV_CHANGED: {
            const uint32_t what = ev->u.changed.what;
            if (what == RESONA_CHANGED_PROGRAM_JOB) {
                poll_edit_job(*s);
            } else if (what == RESONA_CHANGED_MODELS ||
                       what == RESONA_CHANGED_CHAIN ||
                       what == RESONA_CHANGED_PRESET) {
                bind_tuner_rpk(*s);
            } else if (what == RESONA_CHANGED_EFFECT) {
                float v = 0.0f;
                bool changed = false;
                if (s->p->program_effect_param_get(0u, P_MUTE, &v) == RESONA_OK) {
                    const uint8_t m = v >= 0.5f ? 1u : 0u;
                    if (m != s->store.muted) { s->store.muted = m; changed = true; }
                }
                if (s->p->program_effect_param_get(0u, P_REF_PITCH, &v) == RESONA_OK) {
                    int32_t rt = clampi(static_cast<int32_t>(v * 10.0f + 0.5f), 4250, 4550);
                    rt = ((rt + 2) / 5) * 5;
                    if (static_cast<uint16_t>(rt) != s->store.ref_tenths) {
                        s->store.ref_tenths = static_cast<uint16_t>(rt);
                        changed = true;
                    }
                }
                if (s->p->program_effect_param_get(0u, P_PRESET, &v) == RESONA_OK) {
                    const uint8_t pr = static_cast<uint8_t>(clampi(static_cast<int32_t>(v + 0.5f), 0, PRESET_COUNT - 1));
                    if (pr != s->store.preset) { s->store.preset = pr; changed = true; }
                }
                if (changed) store_save(*s);
                s->dirty = true;
            }
            break;
        }
        case RESONA_APP_EV_AUDIO: {
            push_params_to_dsp(*s);
            s->dirty = true;
            break;
        }
        default:
            break;
    }
}

void frame(void *state, uint32_t ms)
{
    AppState *s = static_cast<AppState *>(state);
    if (!s->rpk_ready && !s->dirty) {
        return;
    }

    uint16_t *px = nullptr;
    uint32_t stride = 0u;
    resona_ui *ui = s->p->screen_begin(&px, &stride);
    if (!ui || !px || stride < 320u) return;

    bool tel_ok = false;
    if (s->rpk_ready) {
        const int rc = s->p->program_effect_screen_draw(0u, 1u);
        if (rc >= 0) {
            tel_ok = decode_dsp_telemetry(*s, px, stride);
        }
    }

    // Spec 4.1: update Vernier C-Arc phase theta; snap-lock completely when |cents| <= 0.1c or silent
    if (tel_ok && s->tel_active && resona_fabsf(s->tel_cents) > 0.1f) {
        const float dt = clampf(static_cast<float>(ms) * 0.001f, 0.005f, 0.080f);
        static constexpr float kMaxDegPerSec = 210.0f;
        const float raw_rate = s->tel_cents * 14.0f;
        const float rate = kMaxDegPerSec * fast_tanhf_bounded(raw_rate / kMaxDegPerSec);
        s->theta_deg += rate * dt;
        while (s->theta_deg >= 190.0f) s->theta_deg -= 190.0f;
        while (s->theta_deg < 0.0f) s->theta_deg += 190.0f;
    }

    render_screen(*s, px, stride);

    uint8_t led = s->store.muted ? LED_STANDBY_MUTE : LED_STANDBY_THRU;
    if (s->edit_error != RESONA_OK) {
        led = LED_ERROR;
    } else if (s->tel_active) {
        if (s->tel_cents < -0.5f) led = LED_FLAT;
        else if (s->tel_cents > 0.5f) led = LED_SHARP;
        else led = LED_TUNED;
    }
    apply_led(*s, led, false);

    s->p->screen_present(0, 0, kScreenW, kScreenH);
    s->dirty = false;
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    RESONA_APP_ID, RESONA_APP_NAME, RESONA_APP_VERSION,
    sizeof(AppState), 65536u,
    init, event, frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}
