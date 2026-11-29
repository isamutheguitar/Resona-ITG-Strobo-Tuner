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
// dsp.cpp: +/-0.1 cent YIN + 48 kHz I/Q quadrature strobe tuner DSP engine.
#include "dsp.h"
#include <resona/math.h>

namespace {

// Compile-time quarter-wave sine LUT [0 .. pi/2] (257 floats = 1028 bytes in .rodata)
constexpr float kTwoPi = 6.28318530717959f;
constexpr float kHalfPi = 1.57079632679490f;

constexpr float ct_sin_halfpi(float x)
{
    const float x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f *
               (1.0f - x2 / 72.0f * (1.0f - x2 / 110.0f * (1.0f - x2 / 156.0f))))));
}

struct QuarterSinLut {
    float table[257];
    constexpr QuarterSinLut() : table{}
    {
        for (int i = 0; i <= 256; ++i) {
            table[i] = ct_sin_halfpi((static_cast<float>(i) / 256.0f) * kHalfPi);
        }
    }
};

constexpr QuarterSinLut kSinLut{};

inline float lut_sin_q(uint32_t phase32)
{
    const uint32_t q = (phase32 >> 30) & 3u;
    const uint32_t idx = (phase32 >> 22) & 255u;
    const float mu = static_cast<float>((phase32 >> 10) & 4095u) * (1.0f / 4096.0f);

    float a, b;
    switch (q) {
        case 0u:
            a = kSinLut.table[idx];
            b = kSinLut.table[idx + 1u];
            return a + (b - a) * mu;
        case 1u:
            a = kSinLut.table[256u - idx];
            b = kSinLut.table[255u - idx];
            return a + (b - a) * mu;
        case 2u:
            a = kSinLut.table[idx];
            b = kSinLut.table[idx + 1u];
            return -(a + (b - a) * mu);
        default:
            a = kSinLut.table[256u - idx];
            b = kSinLut.table[255u - idx];
            return -(a + (b - a) * mu);
    }
}

inline void nco_sin_cos(uint32_t phase32, float &s, float &c)
{
    s = lut_sin_q(phase32);
    c = lut_sin_q(phase32 + 0x40000000u);  // +90 deg
}

// High-precision minimax atan2f without libm (< 2e-5 rad error over all quadrants)
inline float fast_atan_unit(float z)
{
    const float z2 = z * z;
    return z * (0.99997726f + z2 * (-0.33262347f + z2 * (0.19354346f +
                z2 * (-0.11643287f + z2 * (0.05265332f - 0.01172120f * z2)))));
}

inline float fast_atan2f(float y, float x)
{
    const float ax = resona_fabsf(x);
    const float ay = resona_fabsf(y);
    if (ax < 1e-18f && ay < 1e-18f) {
        return 0.0f;
    }
    float a;
    if (ax >= ay) {
        a = fast_atan_unit(ay / ax);
    } else {
        a = kHalfPi - fast_atan_unit(ax / ay);
    }
    if (x < 0.0f) {
        a = RESONA_PI - a;
    }
    return y < 0.0f ? -a : a;
}

inline float fast_tanhf_bounded(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

void setup_butterworth_lpf(Biquad &bq, float fc, float fs, float q)
{
    const float w0 = kTwoPi * (fc / fs);
    const float c = resona_cosf(w0);
    const float s = resona_sinf(w0);
    const float alpha = s / (2.0f * q);
    const float inv_a0 = 1.0f / (1.0f + alpha);
    const float one_m_c = 1.0f - c;
    bq.b0 = (one_m_c * 0.5f) * inv_a0;
    bq.b1 = one_m_c * inv_a0;
    bq.b2 = bq.b0;
    bq.a1 = (-2.0f * c) * inv_a0;
    bq.a2 = (1.0f - alpha) * inv_a0;
}

inline float biquad_tick(Biquad &bq, float x)
{
    const float y = bq.b0 * x + bq.z1;
    bq.z1 = bq.b1 * x - bq.a1 * y + bq.z2;
    bq.z2 = bq.b2 * x - bq.a2 * y;
    if (resona_fabsf(bq.z1) < 1e-20f) bq.z1 = 0.0f;
    if (resona_fabsf(bq.z2) < 1e-20f) bq.z2 = 0.0f;
    return y;
}

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float note_target_hz(int32_t midi_note, float ref_hz, uint32_t preset)
{
    const uint32_t p = preset < PRESET_COUNT ? preset : 0u;
    int32_t pc = midi_note % 12;
    if (pc < 0) pc += 12;
    const float offset_cents = kPresetOffsetsCents[p][pc];
    const float semi = static_cast<float>(midi_note - 69) + offset_cents * 0.01f;
    return ref_hz * resona_exp2f(semi * (1.0f / 12.0f));
}

void reset_iq_tracker(Dsp &d, bool reset_visual_phase)
{
    d.i_lp1 = d.i_lp2 = d.i_lp3 = 0.0f;
    d.q_lp1 = d.q_lp2 = d.q_lp3 = 0.0f;
    d.iq_stride_cnt = 0u;
    d.iq_hist_idx = 0u;
    d.iq_hist_valid = 0u;
    for (uint32_t i = 0; i < Dsp::kIqHistLen; ++i) {
        d.iq_hist_i[i] = 0.0f;
        d.iq_hist_q[i] = 0.0f;
    }
    d.ema_df_hz = 0.0f;
    d.filtered_cents = 0.0f;
    d.has_iq_lock = false;
    d.display_cents_timer = 0u;
    d.held_display_cents = 0.0f;
    d.display_cents_valid = false;
    if (reset_visual_phase) {
        d.nco_phase32 = 0u;
        d.vis_phase_rad = 0.0f;
    }
}

void configure_target_note(Dsp &d, int32_t note, bool reset_iq)
{
    const int32_t clamped = note < 12 ? 12 : (note > 96 ? 96 : note);
    const float f_target = note_target_hz(clamped, d.ref_pitch_hz, d.preset);
    d.target_freq_hz = f_target;

    // 32-bit NCO step = round(f_target / sample_rate * 2^32)
    const double scale = 4294967296.0 / static_cast<double>(d.sample_rate);
    d.nco_step32 = static_cast<uint32_t>(static_cast<double>(f_target) * scale + 0.5);

    // 3-stage cascaded single-pole LPF coefficient (tracks f_target):
    // 0.12 * f_target (min 3.5 Hz at B0 = 30.87 Hz) crushes 2nd-harmonic beat by >55 dB
    float fc_iq = f_target * 0.12f;
    if (fc_iq < 3.5f) fc_iq = 3.5f;
    if (fc_iq > 40.0f) fc_iq = 40.0f;
    const float wc = kTwoPi * (fc_iq / d.sample_rate);
    d.iq_lp_alpha = wc / (1.0f + wc);

    if (reset_iq) {
        reset_iq_tracker(d, false);
    }
}

void publish_telemetry(Dsp &d)
{
    const uint32_t active = d.gate_open && d.locked_note >= 0 ? 1u : 0u;
    const int32_t note = active ? d.locked_note : -1;
    const float cents = active ? clampf(d.filtered_cents, -99.9f, 99.9f) : 0.0f;
    const float dcents = active ? clampf(d.display_cents_valid ? d.held_display_cents : d.filtered_cents, -99.9f, 99.9f) : 0.0f;
    const int32_t cx100 = static_cast<int32_t>(cents * 100.0f + (cents >= 0.0f ? 0.5f : -0.5f));
    const int32_t dcx100 = static_cast<int32_t>(dcents * 100.0f + (dcents >= 0.0f ? 0.5f : -0.5f));

    uint32_t phase_bits = 0u;
    __builtin_memcpy(&phase_bits, &d.vis_phase_rad, sizeof(phase_bits));

    __atomic_store_n(&d.tel_note, note, __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_cents_x100, cx100, __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_disp_cents_x100, dcx100, __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_phase_bits, phase_bits, __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_muted, d.muted ? 1u : 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_ref_x10, static_cast<uint32_t>(d.ref_pitch_hz * 10.0f + 0.5f), __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_preset, d.preset, __ATOMIC_RELAXED);
    __atomic_store_n(&d.tel_active, active, __ATOMIC_RELEASE);
}

void finish_yin_detection(Dsp &d)
{
    d.yin_busy = false;
    if (!d.gate_open) {
        return;
    }

    // 1) Find first local minimum below CMND threshold 0.16
    int32_t tau_best = -1;
    for (uint32_t tau = Dsp::kYinTauMin; tau <= Dsp::kYinTauMax - 2u; ++tau) {
        if (d.yin_cmnd[tau] < 0.16f) {
            while (tau + 1u <= Dsp::kYinTauMax - 1u &&
                   d.yin_cmnd[tau + 1u] <= d.yin_cmnd[tau]) {
                ++tau;
            }
            tau_best = static_cast<int32_t>(tau);
            break;
        }
    }

    // Fallback: global minimum if still reasonably periodic (< 0.32)
    if (tau_best < 0) {
        float min_val = 0.32f;
        for (uint32_t tau = Dsp::kYinTauMin; tau <= Dsp::kYinTauMax - 1u; ++tau) {
            if (d.yin_cmnd[tau] < min_val) {
                min_val = d.yin_cmnd[tau];
                tau_best = static_cast<int32_t>(tau);
            }
        }
    }

    if (tau_best < static_cast<int32_t>(Dsp::kYinTauMin)) {
        return;
    }

    // Harmonic-octave recovery: only when tau_best itself is weak (> 0.08) and 2*tau is strongly periodic
    const uint32_t two_tau = static_cast<uint32_t>(tau_best) * 2u;
    if (d.yin_cmnd[static_cast<uint32_t>(tau_best)] > 0.08f && two_tau + 3u <= Dsp::kYinTauMax) {
        uint32_t lo = two_tau > 3u ? two_tau - 3u : Dsp::kYinTauMin;
        uint32_t hi = two_tau + 3u;
        uint32_t sub_idx = lo;
        float sub_min = d.yin_cmnd[lo];
        for (uint32_t k = lo + 1u; k <= hi; ++k) {
            if (d.yin_cmnd[k] < sub_min) {
                sub_min = d.yin_cmnd[k];
                sub_idx = k;
            }
        }
        if (sub_min < 0.25f * d.yin_cmnd[static_cast<uint32_t>(tau_best)] && sub_min < 0.06f) {
            tau_best = static_cast<int32_t>(sub_idx);
        }
    }

    // 2) Parabolic interpolation around tau_best
    float tau_interp = static_cast<float>(tau_best);
    if (tau_best > static_cast<int32_t>(Dsp::kYinTauMin) &&
        tau_best < static_cast<int32_t>(Dsp::kYinTauMax)) {
        const float y0 = d.yin_cmnd[tau_best - 1];
        const float y1 = d.yin_cmnd[tau_best];
        const float y2 = d.yin_cmnd[tau_best + 1];
        const float denom = 2.0f * (2.0f * y1 - y0 - y2);
        if (resona_fabsf(denom) > 1e-12f) {
            const float delta = (y2 - y0) / denom;
            tau_interp += clampf(delta, -0.5f, 0.5f);
        }
    }

    if (tau_interp <= 1.0f) {
        return;
    }
    const float freq_yin = d.yin_rate / tau_interp;
    if (freq_yin < 27.5f || freq_yin > 1400.0f) {
        return;
    }

    // 3) Map to nearest MIDI note relative to ref_pitch_hz + preset offset
    const float raw_midi = 69.0f + 12.0f * resona_log2f(freq_yin / d.ref_pitch_hz);
    int32_t note_cand = static_cast<int32_t>(raw_midi + (raw_midi >= 0.0f ? 0.5f : -0.5f));
    if (note_cand < 12) note_cand = 12;
    if (note_cand > 96) note_cand = 96;

    // Refine boundary check using preset offset of candidate
    const float f_cand = note_target_hz(note_cand, d.ref_pitch_hz, d.preset);
    const float diff_st = 12.0f * resona_log2f(freq_yin / f_cand);
    if (diff_st > 0.5f && note_cand < 96) ++note_cand;
    else if (diff_st < -0.5f && note_cand > 12) --note_cand;

    // 4) Note lock hysteresis at +/-50c boundaries and against octave transients
    if (d.locked_note < 0) {
        d.locked_note = note_cand;
        d.cand_note = note_cand;
        d.cand_streak = 0u;
        configure_target_note(d, note_cand, true);
        // Seed coarse cents from YIN until I/Q settles cleanly
        const float f_tgt = d.target_freq_hz;
        d.filtered_cents = clampf(1200.0f * resona_log2f(freq_yin / f_tgt), -50.0f, 50.0f);
    } else if (note_cand != d.locked_note) {
        const float f_tgt_cand = note_target_hz(note_cand, d.ref_pitch_hz, d.preset);
        const float dist_cents = resona_fabsf(1200.0f * resona_log2f(freq_yin / f_tgt_cand));
        const int32_t diff_semi = note_cand - d.locked_note;
        const bool is_octave_jump = (diff_semi == 12 || diff_semi == -12);

        if (note_cand == d.cand_note) {
            ++d.cand_streak;
        } else {
            d.cand_note = note_cand;
            d.cand_streak = 1u;
        }

        const uint32_t needed = is_octave_jump ? 3u : (dist_cents < 35.0f ? 1u : 2u);
        if (d.cand_streak >= needed) {
            d.locked_note = note_cand;
            d.cand_streak = 0u;
            configure_target_note(d, note_cand, true);
            d.filtered_cents = clampf(1200.0f * resona_log2f(freq_yin / d.target_freq_hz), -50.0f, 50.0f);
        }
    } else {
        d.cand_streak = 0u;
    }
}

void run_yin_step(Dsp &d)
{
    if (!d.yin_busy) return;
    // Compute 2 lags per decimated sample (~17.8 ms complete sweep across 288 lags)
    for (uint32_t step = 0u; step < 2u && d.yin_tau_cursor <= Dsp::kYinTauMax; ++step) {
        const uint32_t tau = d.yin_tau_cursor++;
        float sum = 0.0f;
        for (uint32_t j = 0u; j < Dsp::kYinW; ++j) {
            const float diff = d.yin_snap[j] - d.yin_snap[j + tau];
            sum += diff * diff;
        }
        d.yin_running_sum += sum;
        if (d.yin_running_sum > 1e-18f) {
            d.yin_cmnd[tau] = sum * (static_cast<float>(tau) / d.yin_running_sum);
        } else {
            d.yin_cmnd[tau] = 1.0f;
        }
    }
    if (d.yin_tau_cursor > Dsp::kYinTauMax) {
        finish_yin_detection(d);
    }
}

}  // namespace

void dsp_init(Dsp &d, float sample_rate)
{
    d.sample_rate = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    d.yin_rate = d.sample_rate / static_cast<float>(Dsp::kDecim);
    d.display_cents_period = static_cast<uint32_t>(d.sample_rate * 0.25f + 0.5f);  // 4 Hz display update

    d.muted = false;
    d.mute_target = 1.0f;
    d.ref_pitch_hz = 440.0f;
    d.preset = PRESET_EQUAL;

    // ~5 ms clickless MUTE/THRU ramp
    d.mute_coeff = 1.0f - resona_expf(-1.0f / (0.005f * d.sample_rate));

    // Envelope detector: 3 ms attack, 25 ms energy release (~50 ms RMS decay, silent within ~0.3 s)
    d.env_atk = 1.0f - resona_expf(-1.0f / (0.003f * d.sample_rate));
    d.env_rel = 1.0f - resona_expf(-1.0f / (0.025f * d.sample_rate));

    // 4th-order Butterworth anti-aliasing & harmonic prefilter @ 1450 Hz
    setup_butterworth_lpf(d.lpf1, 1450.0f, d.sample_rate, 0.5411961f);
    setup_butterworth_lpf(d.lpf2, 1450.0f, d.sample_rate, 1.3065630f);

    dsp_reset(d);
}

void dsp_reset(Dsp &d)
{
    d.mute_gain = d.muted ? 0.0f : 1.0f;
    d.dc_x1 = 0.0f;
    d.dc_y1 = 0.0f;
    d.lpf1.z1 = d.lpf1.z2 = 0.0f;
    d.lpf2.z1 = d.lpf2.z2 = 0.0f;

    d.env_sq = 0.0f;
    d.gate_open = false;

    d.decim_cnt = 0u;
    d.yin_write = 0u;
    d.yin_samples_since_hop = 0u;
    d.yin_tau_cursor = 1u;
    d.yin_busy = false;
    d.yin_running_sum = 0.0f;
    for (uint32_t i = 0u; i < Dsp::kYinBufLen; ++i) d.yin_ring[i] = 0.0f;
    for (uint32_t i = 0u; i < Dsp::kYinSnapLen; ++i) d.yin_snap[i] = 0.0f;
    for (uint32_t i = 0u; i <= Dsp::kYinTauMax; ++i) d.yin_cmnd[i] = 1.0f;

    d.locked_note = -1;
    d.cand_note = -1;
    d.cand_streak = 0u;

    d.target_freq_hz = d.ref_pitch_hz;
    d.nco_phase32 = 0u;
    d.nco_step32 = 0u;
    d.iq_lp_alpha = 0.002f;
    reset_iq_tracker(d, true);

    publish_telemetry(d);
}

void dsp_param(Dsp &d, uint32_t index, float value)
{
    switch (index) {
        case P_MUTE: {
            d.muted = value >= 0.5f;
            d.mute_target = d.muted ? 0.0f : 1.0f;
            break;
        }
        case P_REF_PITCH: {
            const float clamped = clampf(value, 425.0f, 455.0f);
            // Quantize cleanly to 0.5 Hz steps
            d.ref_pitch_hz = static_cast<float>(static_cast<int32_t>(clamped * 2.0f + 0.5f)) * 0.5f;
            if (d.locked_note >= 0) {
                configure_target_note(d, d.locked_note, false);
            }
            break;
        }
        case P_PRESET: {
            int32_t idx = static_cast<int32_t>(value + 0.5f);
            if (idx < 0) idx = 0;
            if (idx >= static_cast<int32_t>(PRESET_COUNT)) idx = static_cast<int32_t>(PRESET_COUNT) - 1;
            d.preset = static_cast<uint32_t>(idx);
            if (d.locked_note >= 0) {
                configure_target_note(d, d.locked_note, false);
            }
            break;
        }
        default:
            break;
    }
    publish_telemetry(d);
}

void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames)
{
    // Gate thresholds: open above -52 dBFS RMS (~0.0025), close below -60 dBFS RMS (~0.001)
    static constexpr float kGateOpenSq = 0.0025f * 0.0025f;
    static constexpr float kGateCloseSq = 0.0010f * 0.0010f;

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || resona_fabsf(x) > 1e6f) {
            x = 0.0f;
        }

        // Clickless MUTE / THRU audio path
        d.mute_gain += (d.mute_target - d.mute_gain) * d.mute_coeff;
        if (d.mute_target == 0.0f && resona_fabsf(d.mute_gain) < 1e-6f) {
            d.mute_gain = 0.0f;
        } else if (d.mute_target == 1.0f && resona_fabsf(1.0f - d.mute_gain) < 1e-6f) {
            d.mute_gain = 1.0f;
        }
        out[i] = x * d.mute_gain;

        // 1) DC blocker (~15 Hz HPF, preserves 30.87 Hz B0)
        const float y_dc = x - d.dc_x1 + 0.9980f * d.dc_y1;
        d.dc_x1 = x;
        d.dc_y1 = resona_fabsf(y_dc) < 1e-20f ? 0.0f : y_dc;

        // 2) Signal level envelope & hysteresis gate
        const float x2 = d.dc_y1 * d.dc_y1;
        const float env_c = x2 > d.env_sq ? d.env_atk : d.env_rel;
        d.env_sq += (x2 - d.env_sq) * env_c;
        if (d.env_sq < 1e-24f) d.env_sq = 0.0f;

        if (!d.gate_open && d.env_sq >= kGateOpenSq) {
            d.gate_open = true;
        } else if (d.gate_open && d.env_sq <= kGateCloseSq) {
            d.gate_open = false;
            d.locked_note = -1;
            d.cand_note = -1;
            d.cand_streak = 0u;
            d.yin_busy = false;
            reset_iq_tracker(d, false);
        }

        // 3) 4th-order Butterworth LPF prefilter @ 1450 Hz
        const float lp = biquad_tick(d.lpf2, biquad_tick(d.lpf1, d.dc_y1));

        // 4) 6x Decimation (8000 Hz) + incremental YIN pitch detection
        if (++d.decim_cnt >= Dsp::kDecim) {
            d.decim_cnt = 0u;
            d.yin_ring[d.yin_write] = lp;
            if (++d.yin_write >= Dsp::kYinBufLen) {
                d.yin_write = 0u;
            }
            ++d.yin_samples_since_hop;

            if (d.gate_open && !d.yin_busy && d.yin_samples_since_hop >= 148u) {
                d.yin_samples_since_hop = 0u;
                // Copy chronologically oldest -> newest into linear snapshot buffer
                uint32_t rd = (d.yin_write + Dsp::kYinBufLen - Dsp::kYinSnapLen) % Dsp::kYinBufLen;
                for (uint32_t j = 0u; j < Dsp::kYinSnapLen; ++j) {
                    d.yin_snap[j] = d.yin_ring[rd];
                    if (++rd >= Dsp::kYinBufLen) rd = 0u;
                }
                d.yin_cmnd[0] = 1.0f;
                d.yin_running_sum = 0.0f;
                d.yin_tau_cursor = 1u;
                d.yin_busy = true;
            }
            if (d.yin_busy) {
                run_yin_step(d);
            }
        }

        // 5) 48 kHz I/Q Quadrature Demodulation locked to active note target
        if (d.gate_open && d.locked_note >= 0) {
            float s, c;
            nco_sin_cos(d.nco_phase32, s, c);
            d.nco_phase32 += d.nco_step32;

            // Complex down-conversion: exp(-j*w_target*t) -> I = cos, Q = -sin
            const float mix_i = 2.0f * lp * c;
            const float mix_q = -2.0f * lp * s;

            // 3-stage cascaded single-pole IIR LPF (strong -40+ dB suppression of harmonics/2f)
            const float a = d.iq_lp_alpha;
            d.i_lp1 += (mix_i - d.i_lp1) * a;
            d.i_lp2 += (d.i_lp1 - d.i_lp2) * a;
            d.i_lp3 += (d.i_lp2 - d.i_lp3) * a;
            d.q_lp1 += (mix_q - d.q_lp1) * a;
            d.q_lp2 += (d.q_lp1 - d.q_lp2) * a;
            d.q_lp3 += (d.q_lp2 - d.q_lp3) * a;

            // Every 256 samples (~5.33 ms): cross-product phase discriminator
            if (++d.iq_stride_cnt >= Dsp::kIqStride) {
                d.iq_stride_cnt = 0u;
                const float ic = d.i_lp3;
                const float qc = d.q_lp3;

                d.iq_hist_i[d.iq_hist_idx] = ic;
                d.iq_hist_q[d.iq_hist_idx] = qc;

                if (d.iq_hist_valid > 0u) {
                    const uint32_t max_lag = d.target_freq_hz <= 300.0f ? 8u
                                           : (d.target_freq_hz <= 700.0f ? 4u : 2u);
                    const uint32_t lag = d.iq_hist_valid < max_lag ? d.iq_hist_valid : max_lag;
                    const uint32_t prev_idx = (d.iq_hist_idx + Dsp::kIqHistLen - lag) % Dsp::kIqHistLen;
                    const float ip = d.iq_hist_i[prev_idx];
                    const float qp = d.iq_hist_q[prev_idx];

                    const float mag2 = (ip * ip + qp * qp) * (ic * ic + qc * qc);
                    if (mag2 > 1e-12f) {
                        const float cross = ip * qc - qp * ic;
                        const float dot = ip * ic + qp * qc;
                        const float dtheta = fast_atan2f(cross, dot);
                        const float dt_sec = static_cast<float>(lag * Dsp::kIqStride) / d.sample_rate;
                        const float df_inst = dtheta / (kTwoPi * dt_sec);

                        if (!d.has_iq_lock) {
                            d.ema_df_hz = df_inst;
                            d.has_iq_lock = true;
                        } else {
                            // Fast settle for large jumps, silky low-jitter tracking near 0 cents
                            const float diff_hz = resona_fabsf(df_inst - d.ema_df_hz);
                            const float smooth = diff_hz > (0.01f * d.target_freq_hz) ? 0.35f : 0.14f;
                            d.ema_df_hz += (df_inst - d.ema_df_hz) * smooth;
                        }

                        const float f_meas = clampf(d.target_freq_hz + d.ema_df_hz,
                                                    d.target_freq_hz * 0.5f,
                                                    d.target_freq_hz * 1.5f);
                        d.filtered_cents = clampf(1200.0f * resona_log2f(f_meas / d.target_freq_hz),
                                                  -55.0f, 55.0f);

                        // Advance strobe visual phase strictly from demodulated frequency error df_hz:
                        //  * Sharp (+) -> clockwise, Flat (-) -> counter-clockwise, 0.0c -> stationary
                        //  * Subtle low-octave optical assist (< 110 Hz) keeps bass B0/E1 responsive
                        //  * Bounded per-update step avoids wagon-wheel strobe aliasing at 30 fps
                        const float step_dt = static_cast<float>(Dsp::kIqStride) / d.sample_rate;
                        const float oct_scale = d.target_freq_hz < 110.0f
                                              ? clampf(110.0f / d.target_freq_hz, 1.0f, 3.0f)
                                              : 1.0f;
                        const float raw_dvis = kTwoPi * d.ema_df_hz * step_dt * oct_scale;
                        const float max_step = 0.036f;  // ~0.22 rad max per 33 ms video frame (<30 deg pitch)
                        d.vis_phase_rad += max_step * fast_tanhf_bounded(raw_dvis / max_step);
                        if (d.vis_phase_rad >= kTwoPi) d.vis_phase_rad -= kTwoPi;
                        else if (d.vis_phase_rad < 0.0f) d.vis_phase_rad += kTwoPi;
                    }
                }

                d.iq_hist_idx = (d.iq_hist_idx + 1u) % Dsp::kIqHistLen;
                if (d.iq_hist_valid < Dsp::kIqHistLen - 1u) {
                    ++d.iq_hist_valid;
                }
            }
        }

        // 6) 4 Hz numeric cent readout update (every display_cents_period = 0.25 s samples)
        if (d.gate_open && d.locked_note >= 0) {
            if (!d.display_cents_valid && d.has_iq_lock) {
                d.held_display_cents = d.filtered_cents;
                d.display_cents_valid = true;
                d.display_cents_timer = 0u;
            } else {
                if (++d.display_cents_timer >= d.display_cents_period) {
                    d.display_cents_timer = 0u;
                    d.held_display_cents = d.filtered_cents;
                    d.display_cents_valid = true;
                }
            }
        }
    }

    publish_telemetry(d);
}

void dsp_read_telemetry(const Dsp &d, TunerTelemetry &out)
{
    out.active = __atomic_load_n(&d.tel_active, __ATOMIC_ACQUIRE) != 0u;
    out.note = __atomic_load_n(&d.tel_note, __ATOMIC_RELAXED);
    out.cents = static_cast<float>(__atomic_load_n(&d.tel_cents_x100, __ATOMIC_RELAXED)) * 0.01f;
    out.display_cents = static_cast<float>(__atomic_load_n(&d.tel_disp_cents_x100, __ATOMIC_RELAXED)) * 0.01f;
    const uint32_t pb = __atomic_load_n(&d.tel_phase_bits, __ATOMIC_RELAXED);
    __builtin_memcpy(&out.phase_rad, &pb, sizeof(out.phase_rad));
    out.muted = __atomic_load_n(&d.tel_muted, __ATOMIC_RELAXED) != 0u;
    out.ref_pitch_hz = static_cast<float>(__atomic_load_n(&d.tel_ref_x10, __ATOMIC_RELAXED)) * 0.1f;
    out.preset = __atomic_load_n(&d.tel_preset, __ATOMIC_RELAXED);
}
