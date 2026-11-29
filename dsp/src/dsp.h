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
// dsp.h: state and public interface for ITG STROBO TUNER DSP engine.
#ifndef DSP_H
#define DSP_H

#include <stdint.h>
#include "params.h"

struct Biquad {
    float b0, b1, b2, a1, a2;
    float z1, z2;
};

struct Dsp {
    // 8 kHz decimated YIN configuration (~6.2 KB total buffer footprint)
    static constexpr uint32_t kDecim = 6u;
    static constexpr uint32_t kYinW = 320u;
    static constexpr uint32_t kYinTauMin = 6u;
    static constexpr uint32_t kYinTauMax = 288u;
    static constexpr uint32_t kYinBufLen = 640u;
    static constexpr uint32_t kYinSnapLen = kYinW + kYinTauMax;  // 608
    static constexpr uint32_t kIqStride = 256u;
    static constexpr uint32_t kIqHistLen = 16u;

    // Host sample rate
    float sample_rate;
    float yin_rate;

    // Parameters (retained across dsp_reset)
    bool muted;
    float ref_pitch_hz;
    uint32_t preset;

    // Output mute smoother
    float mute_gain;
    float mute_target;
    float mute_coeff;

    // Input DC blocker + 4th-order anti-aliasing / fundamental prefilter
    float dc_x1;
    float dc_y1;
    Biquad lpf1;
    Biquad lpf2;

    // Signal presence envelope (RMS/peak hysteresis gate)
    float env_sq;
    float env_atk;
    float env_rel;
    bool gate_open;

    // Decimator + YIN ring & amortized analysis
    uint32_t decim_cnt;
    uint32_t yin_write;
    uint32_t yin_samples_since_hop;
    uint32_t yin_tau_cursor;
    bool yin_busy;
    float yin_running_sum;
    float yin_ring[kYinBufLen];
    float yin_snap[kYinSnapLen];
    float yin_cmnd[kYinTauMax + 1u];

    // Note lock with boundary & octave hysteresis
    int32_t locked_note;
    int32_t cand_note;
    uint32_t cand_streak;

    // I/Q quadrature demodulation at sample_rate
    float target_freq_hz;
    uint32_t nco_phase32;
    uint32_t nco_step32;
    float iq_lp_alpha;
    float i_lp1, i_lp2, i_lp3;
    float q_lp1, q_lp2, q_lp3;
    uint32_t iq_stride_cnt;
    uint32_t iq_hist_idx;
    uint32_t iq_hist_valid;
    float iq_hist_i[kIqHistLen];
    float iq_hist_q[kIqHistLen];
    float ema_df_hz;
    float vis_phase_rad;
    float filtered_cents;
    bool has_iq_lock;

    // 4 Hz sampled numeric cent display state
    uint32_t display_cents_period;
    uint32_t display_cents_timer;
    float held_display_cents;
    bool display_cents_valid;

    // Lock-free telemetry snapshot written by audio thread, read by UI thread
    uint32_t tel_active;
    int32_t tel_note;
    int32_t tel_cents_x100;
    int32_t tel_disp_cents_x100;
    uint32_t tel_phase_bits;
    uint32_t tel_muted;
    uint32_t tel_ref_x10;
    uint32_t tel_preset;
};

void dsp_init(Dsp &d, float sample_rate = 48000.0f);
void dsp_reset(Dsp &d);
void dsp_param(Dsp &d, uint32_t index, float value);
void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames);

// Lock-free UI reads
struct TunerTelemetry {
    bool active;
    int32_t note;
    float cents;
    float display_cents;
    float phase_rad;
    bool muted;
    float ref_pitch_hz;
    uint32_t preset;
};

void dsp_read_telemetry(const Dsp &d, TunerTelemetry &out);

#endif
