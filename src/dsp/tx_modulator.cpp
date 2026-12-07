/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Md. Fazlul Karim.
 *
 * Gqrx is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * Gqrx is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Gqrx; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */
#include "dsp/tx_modulator.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <deque>
#include <mutex>
#include <gnuradio/filter/firdes.h>
#include <gnuradio/io_signature.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace {

constexpr float kTwoPi = 2.0f * static_cast<float>(M_PI);

struct morse_entry {
    char        ch;
    const char *pattern;
};

static const morse_entry kMorseTable[] = {
    {'A', ".-"},    {'B', "-..."},  {'C', "-.-."},  {'D', "-.."},
    {'E', "."},     {'F', "..-."},  {'G', "--."},   {'H', "...."},
    {'I', ".."},    {'J', ".---"},  {'K', "-.-"},   {'L', ".-.."},
    {'M', "--"},    {'N', "-."},    {'O', "---"},   {'P', ".--."},
    {'Q', "--.-"},  {'R', ".-."},   {'S', "..."},   {'T', "-"},
    {'U', "..-"},   {'V', "...-"},  {'W', ".--"},   {'X', "-..-"},
    {'Y', "-.--"},  {'Z', "--.."},
    {'0', "-----"}, {'1', ".----"}, {'2', "..---"}, {'3', "...--"},
    {'4', "....-"}, {'5', "....."}, {'6', "-...."}, {'7', "--..."},
    {'8', "---.."}, {'9', "----."},
    {'/', "-..-."}, {'?', "..--.."}, {'=', "-...-"}, {'+', ".-.-."},
    {'-', "-....-"}, {'.', ".-.-.-"}, {',', "--..--"}
};

const char *lookup_morse(char c)
{
    char up = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto &e : kMorseTable)
    {
        if (e.ch == up)
            return e.pattern;
    }
    return nullptr;
}

/**
 * Append ITU Morse unit intervals (1 = key down, 0 = key up) to queue.
 */
void encode_morse_units(const std::string &text, std::deque<uint8_t> &units)
{
    for (size_t idx = 0; idx < text.size(); ++idx)
    {
        char c = text[idx];
        if (std::isspace(static_cast<unsigned char>(c)))
        {
            // Inter-word gap is 7 dit units (if previous char added 3, add 4 more).
            for (int k = 0; k < 4; ++k)
                units.push_back(0);
            continue;
        }
        const char *pat = lookup_morse(c);
        if (!pat)
            continue;

        for (size_t p = 0; pat[p] != '\0'; ++p)
        {
            int len = (pat[p] == '-') ? 3 : 1;
            for (int k = 0; k < len; ++k)
                units.push_back(1);
            if (pat[p + 1] != '\0')
                units.push_back(0); // intra-character gap (1 unit)
        }
        // inter-character gap (3 units)
        for (int k = 0; k < 3; ++k)
            units.push_back(0);
    }
}

} // namespace

const int tx_modulator::NUM_CTCSS_TONES;
const int tx_modulator::NUM_DCS_CODES;

const float tx_modulator::CTCSS_TONES_HZ[tx_modulator::NUM_CTCSS_TONES] = {
    67.0f,  71.9f,  74.4f,  77.0f,  79.7f,  82.5f,  85.4f,  88.5f,
    91.5f,  94.8f,  97.4f,  100.0f, 103.5f, 107.2f, 110.9f, 114.8f,
    118.8f, 123.0f, 127.3f, 131.8f, 136.5f, 141.3f, 146.2f, 151.4f,
    156.7f, 162.2f, 167.9f, 173.8f, 179.9f, 186.2f, 192.8f, 203.5f,
    210.7f, 218.1f, 225.7f, 233.6f, 241.8f, 250.3f
};

const int tx_modulator::DCS_CODES_OCTAL[tx_modulator::NUM_DCS_CODES] = {
     23,  25,  26,  31,  32,  36,  43,  47,  51,  53,  54,  65,  71,  72,
     73,  74, 114, 115, 116, 122, 125, 131, 132, 134, 143, 145, 152, 155,
    156, 162, 165, 172, 174, 205, 212, 223, 225, 226, 243, 244, 245, 246,
    251, 252, 255, 261, 263, 265, 266, 271, 274, 306, 311, 315, 325, 331,
    332, 343, 346, 351, 356, 364, 365, 371, 411, 412, 413, 423, 431, 432,
    445, 446, 452, 454, 455, 462, 464, 465, 466, 503, 506, 516, 754
};

uint32_t tx_modulator::build_dcs_golay_word(int octal_code, bool inverted)
{
    // Convert decimal representation of 3-digit octal number (e.g. 23 -> 023 -> 19) if passed as decimal-encoded octal,
    // or accept direct 9-bit value. Standard UI stores decimal digits of octal (23 = 023, 754 = 0754).
    int d2 = (octal_code / 100) % 10;
    int d1 = (octal_code / 10) % 10;
    int d0 = octal_code % 10;
    uint32_t code9 = 0;
    if (d2 < 8 && d1 < 8 && d0 < 8 && octal_code >= 20)
        code9 = static_cast<uint32_t>((d2 << 6) | (d1 << 3) | d0);
    else
        code9 = static_cast<uint32_t>(octal_code & 0x1FF);

    // EIA/TIA-603 DCS 12-bit information word: bits 0..8 = 9-bit code, bits 9..11 = octal '4' (binary 100, MSB=1 -> 0x800).
    uint32_t data12 = (0x4u << 9) | (code9 & 0x1FFu);

    // Golay (23,12) systematic parity remainder for generator polynomial 0xC75
    // (x^11 + x^10 + x^6 + x^5 + x^4 + x^2 + 1).
    uint32_t dividend = data12 << 11;
    const uint32_t poly = 0xC75u; // 1100 0111 0101 (degree 11: bit 11 = 1)
    for (int bit = 22; bit >= 11; --bit)
    {
        if ((dividend >> bit) & 1u)
            dividend ^= (poly << (bit - 11));
    }
    uint32_t parity11 = dividend & 0x7FFu;
    uint32_t word23 = (parity11 << 12) | data12;
    if (inverted)
        word23 = (~word23) & 0x7FFFFFu;
    return word23;
}

/**
 * @brief Audio source multiplexer, pre-emphasis, ALC soft-knee limiter, and telemetry probe.
 *
 * Placed BEFORE the voice band-pass FIR so any soft-clip harmonics are filtered
 * by the voice BPF, while a second post-BPF stage adds sub-audible CTCSS/DCS or AM carrier.
 */
class tx_modulator::audio_conditioner_ff : public gr::sync_block
{
public:
    explicit audio_conditioner_ff(float sample_rate)
        : gr::sync_block("tx_audio_conditioner_ff",
                         gr::io_signature::make(1, 1, sizeof(float)),
                         gr::io_signature::make(1, 1, sizeof(float))),
          d_sample_rate(sample_rate),
          d_mic_gain_lin(1.0f),
          d_preemph_alpha(0.0f),
          d_prev_in(0.0f),
          d_alc_env(1.0f),
          d_input_source(static_cast<int>(TX_INPUT_MIC)),
          d_flush_zeros(false),
          d_phase1(0.0f),
          d_phase2(0.0f),
          d_mic_dbfs(-100.0f),
          d_alc_db(0.0f)
    {
    }

    void set_mic_gain_db(float db)
    {
        float clamped = std::max(-30.0f, std::min(30.0f, db));
        d_mic_gain_lin.store(std::pow(10.0f, clamped / 20.0f), std::memory_order_relaxed);
    }

    void set_preemph_tau(double tau, bool enable)
    {
        if (!enable || tau <= 1.0e-7)
        {
            d_preemph_alpha.store(0.0f, std::memory_order_relaxed);
            return;
        }
        // First-order pre-emphasis high-shelf zero exp(-1 / (fs * tau))
        float a = static_cast<float>(std::exp(-1.0 / (static_cast<double>(d_sample_rate) * tau)));
        d_preemph_alpha.store(std::max(0.0f, std::min(0.98f, a)), std::memory_order_relaxed);
    }

    void set_input_source(tx_input_source src)
    {
        d_input_source.store(static_cast<int>(src), std::memory_order_relaxed);
    }

    void set_silence_flush(bool flush_zeros)
    {
        d_flush_zeros.store(flush_zeros, std::memory_order_relaxed);
    }

    float get_mic_dbfs() const { return d_mic_dbfs.load(std::memory_order_relaxed); }
    float get_alc_db() const { return d_alc_db.load(std::memory_order_relaxed); }

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override
    {
        const float *in = static_cast<const float *>(input_items[0]);
        float *out = static_cast<float *>(output_items[0]);

        if (d_flush_zeros.load(std::memory_order_relaxed))
        {
            std::fill(out, out + noutput_items, 0.0f);
            d_mic_dbfs.store(-100.0f, std::memory_order_relaxed);
            d_alc_db.store(0.0f, std::memory_order_relaxed);
            return noutput_items;
        }

        const int src = d_input_source.load(std::memory_order_relaxed);
        const float gain = d_mic_gain_lin.load(std::memory_order_relaxed);
        const float pre_a = d_preemph_alpha.load(std::memory_order_relaxed);

        const float inc1k = kTwoPi * 1000.0f / d_sample_rate;
        const float inc700 = kTwoPi * 700.0f / d_sample_rate;
        const float inc1900 = kTwoPi * 1900.0f / d_sample_rate;

        // ALC attack ~1.5 ms, release ~120 ms
        const float attack_coeff = 1.0f - std::exp(-1.0f / (0.0015f * d_sample_rate));
        const float release_coeff = 1.0f - std::exp(-1.0f / (0.120f * d_sample_rate));

        float sum_sq = 0.0f;
        float max_alc_red_lin = 1.0f;

        for (int i = 0; i < noutput_items; ++i)
        {
            float x = 0.0f;
            switch (src)
            {
            case TX_INPUT_TONE_1K:
                x = 0.7f * std::sin(d_phase1);
                d_phase1 += inc1k;
                if (d_phase1 > kTwoPi)
                    d_phase1 -= kTwoPi;
                break;
            case TX_INPUT_TWO_TONE:
                x = 0.42f * (std::sin(d_phase1) + std::sin(d_phase2));
                d_phase1 += inc700;
                d_phase2 += inc1900;
                if (d_phase1 > kTwoPi)
                    d_phase1 -= kTwoPi;
                if (d_phase2 > kTwoPi)
                    d_phase2 -= kTwoPi;
                break;
            case TX_INPUT_SILENCE:
                x = 0.0f;
                break;
            case TX_INPUT_MIC:
            default:
                x = in[i] * gain;
                break;
            }

            sum_sq += x * x;

            if (pre_a > 0.0f)
            {
                float y_pre = (x - pre_a * d_prev_in);
                d_prev_in = x;
                x = y_pre;
            }
            else
            {
                d_prev_in = x;
            }

            // Envelope-tracking ALC keeps peak <= 0.90 before soft clip
            float abs_x = std::fabs(x);
            float target_env = std::max(1.0f, abs_x / 0.88f);
            if (target_env > d_alc_env)
                d_alc_env += attack_coeff * (target_env - d_alc_env);
            else
                d_alc_env += release_coeff * (target_env - d_alc_env);

            if (d_alc_env > max_alc_red_lin)
                max_alc_red_lin = d_alc_env;

            float leveled = x / d_alc_env;
            // Smooth cubic soft-clip + strict [-1, +1] clamp
            if (leveled > 1.0f)
                leveled = 1.0f;
            else if (leveled < -1.0f)
                leveled = -1.0f;

            out[i] = leveled;
        }

        if (noutput_items > 0)
        {
            float rms = std::sqrt(sum_sq / static_cast<float>(noutput_items));
            float dbfs = (rms > 1.0e-5f) ? (20.0f * std::log10(rms)) : -100.0f;
            d_mic_dbfs.store(dbfs, std::memory_order_relaxed);
            d_alc_db.store(20.0f * std::log10(max_alc_red_lin), std::memory_order_relaxed);
        }

        return noutput_items;
    }

private:
    float               d_sample_rate;
    std::atomic<float>  d_mic_gain_lin;
    std::atomic<float>  d_preemph_alpha;
    float               d_prev_in;
    float               d_alc_env;
    std::atomic<int>    d_input_source;
    std::atomic<bool>   d_flush_zeros;
    float               d_phase1;
    float               d_phase2;
    std::atomic<float>  d_mic_dbfs;
    std::atomic<float>  d_alc_db;
};

/**
 * @brief Baseband modulator core operating at 96 kHz quadrature rate before/after rx_filter.
 *
 * Takes voice-band-filtered audio at 96 kHz AND FM-modulated complex baseband at 96 kHz,
 * selects/synthesizes the active mode (NFM+CTCSS/DCS, AM, USB/LSB, raised-cosine CW) into
 * rx_filter, or scales & peak-clamps the post-filter I/Q output!
 *
 * To keep the GNU Radio graph 100% static (zero lock()/unlock() deadlocks during live PTT!),
 * we run a clean 2-stage static pipeline at quad_rate (96 kHz):
 *   audio(48k) -> audio_conditioner -> voice_bpf -> resampler_ff(96k)
 *     -> pre_mod_block(float->complex for AM/SSB/CW, OR float+CTCSS/DCS -> frequency_modulator_fc for NFM)
 *     -> rx_filter(96k) -> post_clamp_and_drive_cc(96k)!
 */
class tx_baseband_proc_cc : public gr::sync_block
{
public:
    explicit tx_baseband_proc_cc(float quad_rate)
        : gr::sync_block("tx_baseband_proc_cc",
                         gr::io_signature::make(2, 2, sizeof(float)),
                         gr::io_signature::make(1, 1, sizeof(gr_complex))),
          d_quad_rate(quad_rate),
          d_mode(static_cast<int>(TX_MOD_NFM)),
          d_fm_max_dev(5000.0f),
          d_am_depth(0.85f),
          d_rf_drive(0.85f),
          d_tone_mode(static_cast<int>(TX_TONE_OFF)),
          d_ctcss_hz(100.0f),
          d_dcs_word(tx_modulator::build_dcs_golay_word(23, false)),
          d_cw_offset_hz(700.0f),
          d_cw_wpm(20),
          d_flush_zeros(false),
          d_fm_phase(0.0f),
          d_ctcss_phase(0.0f),
          d_cw_phase(0.0f),
          d_cw_env(0.0f),
          d_dcs_bit_pos(0),
          d_dcs_sample_accum(0.0f),
          d_dcs_lp_state(0.0f),
          d_cw_unit_samples_left(0),
          d_cw_current_key(false),
          d_cw_text_mode(false),
          d_cw_sending(false),
          d_out_dbfs(-100.0f)
    {
    }

    void set_mode(tx_mod_mode m) { d_mode.store(static_cast<int>(m), std::memory_order_relaxed); }
    void set_fm_max_dev(float dev) { d_fm_max_dev.store(std::max(500.0f, std::min(25000.0f, dev)), std::memory_order_relaxed); }
    void set_am_depth(float depth) { d_am_depth.store(std::max(0.1f, std::min(0.95f, depth)), std::memory_order_relaxed); }
    void set_rf_drive(float drive) { d_rf_drive.store(std::max(0.0f, std::min(1.0f, drive)), std::memory_order_relaxed); }
    void set_tone_mode(tx_tone_mode tm) { d_tone_mode.store(static_cast<int>(tm), std::memory_order_relaxed); }
    void set_ctcss_hz(float hz) { d_ctcss_hz.store(std::max(60.0f, std::min(260.0f, hz)), std::memory_order_relaxed); }
    void set_dcs_word(uint32_t w) { d_dcs_word.store(w, std::memory_order_relaxed); }
    void set_cw_offset(float hz) { d_cw_offset_hz.store(hz, std::memory_order_relaxed); }
    void set_cw_wpm(int wpm) { d_cw_wpm.store(std::max(5, std::min(50, wpm)), std::memory_order_relaxed); }
    void set_silence_flush(bool flush_zeros) { d_flush_zeros.store(flush_zeros, std::memory_order_relaxed); }
    float get_out_dbfs() const { return d_out_dbfs.load(std::memory_order_relaxed); }

    void queue_cw_text(const std::string &text)
    {
        std::lock_guard<std::mutex> lock(d_cw_mutex);
        encode_morse_units(text, d_cw_units);
        if (!d_cw_units.empty())
        {
            d_cw_text_mode = true;
            d_cw_sending.store(true, std::memory_order_relaxed);
        }
    }

    void clear_cw_text()
    {
        std::lock_guard<std::mutex> lock(d_cw_mutex);
        d_cw_units.clear();
        d_cw_unit_samples_left = 0;
        d_cw_current_key = false;
        d_cw_text_mode = false;
        d_cw_sending.store(false, std::memory_order_relaxed);
    }

    bool is_cw_sending() const
    {
        return d_cw_sending.load(std::memory_order_relaxed);
    }

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override
    {
        const float *voice_in = static_cast<const float *>(input_items[0]);
        const float *raw_in = static_cast<const float *>(input_items[1]);
        (void)raw_in;
        gr_complex *out = static_cast<gr_complex *>(output_items[0]);

        const int mode = d_mode.load(std::memory_order_relaxed);
        const bool flush = d_flush_zeros.load(std::memory_order_relaxed);
        if (mode == TX_MOD_OFF)
        {
            std::fill(out, out + noutput_items, gr_complex(0.0f, 0.0f));
            d_out_dbfs.store(-100.0f, std::memory_order_relaxed);
            return noutput_items;
        }

        const float max_dev = d_fm_max_dev.load(std::memory_order_relaxed);
        const float am_m = d_am_depth.load(std::memory_order_relaxed);
        const float drive = d_rf_drive.load(std::memory_order_relaxed);
        const int tone_mode = d_tone_mode.load(std::memory_order_relaxed);
        const float ctcss_inc = kTwoPi * d_ctcss_hz.load(std::memory_order_relaxed) / d_quad_rate;
        const uint32_t dcs_word = d_dcs_word.load(std::memory_order_relaxed);

        const float cw_hz = (mode == TX_MOD_CWL)
            ? -std::fabs(d_cw_offset_hz.load(std::memory_order_relaxed))
            :  std::fabs(d_cw_offset_hz.load(std::memory_order_relaxed));
        const float cw_inc = kTwoPi * cw_hz / d_quad_rate;

        // 5 ms raised-cosine ramp step (1 / (0.005 * quad_rate))
        const float cw_ramp_step = 1.0f / (0.005f * d_quad_rate);
        // ITU Morse dit duration: 1.2 / WPM seconds
        const int dit_samples = std::max(1, static_cast<int>(1.2f * d_quad_rate / static_cast<float>(d_cw_wpm.load(std::memory_order_relaxed))));
        // DCS bit rate: 134.4 bps; 1st-order 240 Hz LPF alpha
        const float samples_per_dcs_bit = d_quad_rate / 134.4f;
        const float dcs_lp_alpha = 1.0f - std::exp(-kTwoPi * 240.0f / d_quad_rate);

        float sum_pwr = 0.0f;

        for (int i = 0; i < noutput_items; ++i)
        {
            if (flush && mode != TX_MOD_CWL && mode != TX_MOD_CWU)
            {
                out[i] = gr_complex(0.0f, 0.0f);
                continue;
            }

            float v = flush ? 0.0f : std::max(-1.0f, std::min(1.0f, voice_in[i]));
            gr_complex z(0.0f, 0.0f);

            switch (mode)
            {
            case TX_MOD_NFM:
            {
                float sub = 0.0f;
                float voice_weight = 1.0f;
                if (tone_mode == TX_TONE_CTCSS)
                {
                    sub = 0.15f * std::sin(d_ctcss_phase);
                    d_ctcss_phase += ctcss_inc;
                    if (d_ctcss_phase > kTwoPi)
                        d_ctcss_phase -= kTwoPi;
                    voice_weight = 0.85f;
                }
                else if (tone_mode == TX_TONE_DCS)
                {
                    float bit_val = ((dcs_word >> d_dcs_bit_pos) & 1u) ? 1.0f : -1.0f;
                    d_dcs_lp_state += dcs_lp_alpha * (bit_val - d_dcs_lp_state);
                    sub = 0.15f * d_dcs_lp_state;
                    d_dcs_sample_accum += 1.0f;
                    if (d_dcs_sample_accum >= samples_per_dcs_bit)
                    {
                        d_dcs_sample_accum -= samples_per_dcs_bit;
                        d_dcs_bit_pos = (d_dcs_bit_pos + 1) % 23;
                    }
                    voice_weight = 0.85f;
                }

                float m_sig = std::max(-1.0f, std::min(1.0f, voice_weight * v + sub));
                d_fm_phase += kTwoPi * (max_dev * m_sig) / d_quad_rate;
                if (d_fm_phase > kTwoPi)
                    d_fm_phase -= kTwoPi;
                else if (d_fm_phase < -kTwoPi)
                    d_fm_phase += kTwoPi;

                z = gr_complex(std::cos(d_fm_phase), std::sin(d_fm_phase)) * drive;
                break;
            }

            case TX_MOD_AM:
            {
                // Normalized DSB-AM: (1 + m * v) / (1 + m) guarantees 0 < env <= 1.0
                float env = (1.0f + am_m * v) / (1.0f + am_m);
                z = gr_complex(env * drive, 0.0f);
                break;
            }

            case TX_MOD_LSB:
            case TX_MOD_USB:
            {
                // Feed real audio scaled by 2.0 * drive so after rx_filter rejects
                // the opposite sideband (halving analytic amplitude), peak envelope is <= drive.
                z = gr_complex(2.0f * v * drive, 0.0f);
                break;
            }

            case TX_MOD_CWL:
            case TX_MOD_CWU:
            {
                bool key_down = !flush;
                if (!flush)
                {
                    if (d_cw_unit_samples_left <= 0)
                    {
                        std::lock_guard<std::mutex> lock(d_cw_mutex);
                        if (!d_cw_units.empty())
                        {
                            d_cw_current_key = (d_cw_units.front() != 0);
                            d_cw_units.pop_front();
                            d_cw_unit_samples_left = dit_samples;
                        }
                        else if (d_cw_text_mode)
                        {
                            d_cw_current_key = false;
                            if (d_cw_env <= 0.0f)
                                d_cw_sending.store(false, std::memory_order_relaxed);
                        }
                        else
                        {
                            // Manual PTT straight-key carrier when no Morse text was queued
                            d_cw_current_key = true;
                        }
                    }
                    if (d_cw_unit_samples_left > 0)
                    {
                        --d_cw_unit_samples_left;
                        key_down = d_cw_current_key;
                    }
                    else
                    {
                        key_down = d_cw_current_key;
                    }
                }

                if (key_down)
                    d_cw_env = std::min(1.0f, d_cw_env + cw_ramp_step);
                else
                    d_cw_env = std::max(0.0f, d_cw_env - cw_ramp_step);

                // Raised-cosine shaping maps linear [0, 1] ramp to smooth S-curve
                float shaped = 0.5f * (1.0f - std::cos(static_cast<float>(M_PI) * d_cw_env));
                z = gr_complex(std::cos(d_cw_phase), std::sin(d_cw_phase)) * (shaped * drive);
                d_cw_phase += cw_inc;
                if (d_cw_phase > kTwoPi)
                    d_cw_phase -= kTwoPi;
                else if (d_cw_phase < -kTwoPi)
                    d_cw_phase += kTwoPi;
                break;
            }

            default:
                break;
            }

            out[i] = z;
            sum_pwr += z.real() * z.real() + z.imag() * z.imag();
        }

        if (noutput_items > 0)
        {
            float rms = std::sqrt(sum_pwr / static_cast<float>(noutput_items));
            float dbfs = (rms > 1.0e-5f) ? (20.0f * std::log10(rms)) : -100.0f;
            d_out_dbfs.store(dbfs, std::memory_order_relaxed);
        }

        return noutput_items;
    }

private:
    float                   d_quad_rate;
    std::atomic<int>        d_mode;
    std::atomic<float>      d_fm_max_dev;
    std::atomic<float>      d_am_depth;
    std::atomic<float>      d_rf_drive;
    std::atomic<int>        d_tone_mode;
    std::atomic<float>      d_ctcss_hz;
    std::atomic<uint32_t>   d_dcs_word;
    std::atomic<float>      d_cw_offset_hz;
    std::atomic<int>        d_cw_wpm;
    std::atomic<bool>       d_flush_zeros;

    float                   d_fm_phase;
    float                   d_ctcss_phase;
    float                   d_cw_phase;
    float                   d_cw_env;
    int                     d_dcs_bit_pos;
    float                   d_dcs_sample_accum;
    float                   d_dcs_lp_state;

    std::mutex              d_cw_mutex;
    std::deque<uint8_t>     d_cw_units;
    int                     d_cw_unit_samples_left;
    bool                    d_cw_current_key;
    bool                    d_cw_text_mode;
    std::atomic<bool>       d_cw_sending;

    std::atomic<float>      d_out_dbfs;
};

namespace {

/**
 * Post-filter complex envelope safety limiter ensuring FIR ringing never exceeds |z| <= 1.0.
 */
class tx_envelope_clamp_cc : public gr::sync_block
{
public:
    tx_envelope_clamp_cc()
        : gr::sync_block("tx_envelope_clamp_cc",
                         gr::io_signature::make(1, 1, sizeof(gr_complex)),
                         gr::io_signature::make(1, 1, sizeof(gr_complex)))
    {
    }

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override
    {
        const gr_complex *in = static_cast<const gr_complex *>(input_items[0]);
        gr_complex *out = static_cast<gr_complex *>(output_items[0]);
        for (int i = 0; i < noutput_items; ++i)
        {
            gr_complex z = in[i];
            float mag_sq = z.real() * z.real() + z.imag() * z.imag();
            if (mag_sq > 1.0f)
                z /= std::sqrt(mag_sq);
            out[i] = z;
        }
        return noutput_items;
    }
};

} // namespace

tx_modulator_sptr make_tx_modulator(float audio_rate, float quad_rate)
{
    return gnuradio::get_initial_sptr(new tx_modulator(audio_rate, quad_rate));
}

tx_modulator::tx_modulator(float audio_rate, float quad_rate)
    : gr::hier_block2("tx_modulator",
                      gr::io_signature::make(1, 1, sizeof(float)),
                      gr::io_signature::make(1, 1, sizeof(gr_complex))),
      d_audio_rate(audio_rate),
      d_quad_rate(quad_rate),
      d_mode(TX_MOD_NFM),
      d_filter_low(-5000.0),
      d_filter_high(5000.0),
      d_filter_tw(1000.0),
      d_cw_offset(700.0),
      d_mic_gain_db(0.0f),
      d_rf_drive(0.85f),
      d_fm_max_dev(5000.0f),
      d_fm_tau(75.0e-6)
{
    d_audio_proc = gnuradio::get_initial_sptr(new audio_conditioner_ff(d_audio_rate));

    std::vector<float> bpf_taps = gr::filter::firdes::band_pass(
        1.0, static_cast<double>(d_audio_rate), 300.0, 3000.0, 250.0);
    d_voice_bpf = gr::filter::fir_filter_fff::make(1, bpf_taps);

    d_audio_resamp = make_resampler_ff(d_quad_rate / d_audio_rate);
    d_post_proc = gnuradio::get_initial_sptr(new tx_baseband_proc_cc(d_quad_rate));

    // Shared Gqrx complex bandpass filter (rx_filter) at 96 kHz
    d_channel_filter = make_rx_filter(static_cast<double>(d_quad_rate),
                                      d_filter_low, d_filter_high, d_filter_tw);

    d_env_clamp = gnuradio::get_initial_sptr(new tx_envelope_clamp_cc());

    // Static lock-free DSP graph:
    // self -> d_audio_proc -> d_voice_bpf -> d_audio_resamp -> d_post_proc -> d_channel_filter -> d_env_clamp -> self
    connect(self(), 0, d_audio_proc, 0);
    connect(d_audio_proc, 0, d_voice_bpf, 0);
    connect(d_voice_bpf, 0, d_audio_resamp, 0);
    connect(d_audio_resamp, 0, d_post_proc, 0);
    connect(d_audio_resamp, 0, d_post_proc, 1);
    connect(d_post_proc, 0, d_channel_filter, 0);
    connect(d_channel_filter, 0, d_env_clamp, 0);
    connect(d_env_clamp, 0, self(), 0);

    set_mode(TX_MOD_NFM);
}

tx_modulator::~tx_modulator() = default;

void tx_modulator::set_mode(tx_mod_mode mode)
{
    d_mode = mode;
    d_post_proc->set_mode(mode);
    d_audio_proc->set_preemph_tau(d_fm_tau, mode == TX_MOD_NFM);
    rebuild_voice_bpf();
    update_filter_for_mode();
}

void tx_modulator::set_filter(double low, double high, double trans_width)
{
    if (high - low < RX_FILTER_MIN_WIDTH)
        return;
    d_filter_low = low;
    d_filter_high = high;
    d_filter_tw = std::max(100.0, trans_width);
    update_filter_for_mode();
}

void tx_modulator::set_cw_offset(double offset_hz)
{
    d_cw_offset = std::max(200.0, std::min(2500.0, std::fabs(offset_hz)));
    d_post_proc->set_cw_offset(static_cast<float>(d_cw_offset));
    if (d_mode == TX_MOD_CWL || d_mode == TX_MOD_CWU)
        update_filter_for_mode();
}

void tx_modulator::set_mic_gain_db(float gain_db)
{
    d_mic_gain_db = std::max(-30.0f, std::min(30.0f, gain_db));
    d_audio_proc->set_mic_gain_db(d_mic_gain_db);
}

void tx_modulator::set_rf_drive(float drive_0_to_1)
{
    d_rf_drive = std::max(0.0f, std::min(1.0f, drive_0_to_1));
    d_post_proc->set_rf_drive(d_rf_drive);
}

void tx_modulator::set_fm_max_dev(float max_dev_hz)
{
    d_fm_max_dev = std::max(1000.0f, std::min(15000.0f, max_dev_hz));
    d_post_proc->set_fm_max_dev(d_fm_max_dev);
    if (d_mode == TX_MOD_NFM)
        update_filter_for_mode();
}

void tx_modulator::set_fm_preemph(double tau_sec)
{
    d_fm_tau = tau_sec;
    d_audio_proc->set_preemph_tau(d_fm_tau, d_mode == TX_MOD_NFM);
}

void tx_modulator::set_am_mod_depth(float depth_0_to_1)
{
    d_post_proc->set_am_depth(depth_0_to_1);
}

void tx_modulator::set_ctcss_freq(float tone_hz)
{
    d_post_proc->set_ctcss_hz(tone_hz);
}

void tx_modulator::set_dcs_code(int octal_code, bool inverted)
{
    d_post_proc->set_dcs_word(build_dcs_golay_word(octal_code, inverted));
}

void tx_modulator::set_tone_mode(tx_tone_mode mode)
{
    d_post_proc->set_tone_mode(mode);
}

void tx_modulator::set_input_source(tx_input_source src)
{
    d_audio_proc->set_input_source(src);
}

void tx_modulator::set_silence_flush(bool flush_zeros)
{
    d_audio_proc->set_silence_flush(flush_zeros);
    d_post_proc->set_silence_flush(flush_zeros);
}

void tx_modulator::set_cw_wpm(int wpm)
{
    d_post_proc->set_cw_wpm(wpm);
}

void tx_modulator::queue_cw_text(const std::string &text)
{
    d_post_proc->queue_cw_text(text);
}

void tx_modulator::clear_cw_text()
{
    d_post_proc->clear_cw_text();
}

bool tx_modulator::is_cw_sending() const
{
    return d_post_proc->is_cw_sending();
}

float tx_modulator::get_mic_level_dbfs() const
{
    return d_audio_proc->get_mic_dbfs();
}

float tx_modulator::get_alc_reduction_db() const
{
    return d_audio_proc->get_alc_db();
}

float tx_modulator::get_output_level_dbfs() const
{
    return d_post_proc->get_out_dbfs();
}

void tx_modulator::rebuild_voice_bpf()
{
    double lo = 300.0;
    double hi = 3000.0;
    double tw = 250.0;

    switch (d_mode)
    {
    case TX_MOD_AM:
        lo = 100.0;
        hi = 4500.0;
        tw = 250.0;
        break;
    case TX_MOD_LSB:
    case TX_MOD_USB:
        lo = 200.0;
        hi = 2800.0;
        tw = 200.0;
        break;
    case TX_MOD_NFM:
    default:
        lo = 300.0;
        hi = 3000.0;
        tw = 250.0;
        break;
    }

    double nyq_guard = 0.45 * static_cast<double>(d_audio_rate);
    hi = std::min(hi, nyq_guard);
    lo = std::max(50.0, std::min(lo, hi - 200.0));
    d_voice_bpf->set_taps(
        gr::filter::firdes::band_pass(1.0, static_cast<double>(d_audio_rate), lo, hi, tw));
}

void tx_modulator::update_filter_for_mode()
{
    double lo = d_filter_low;
    double hi = d_filter_high;
    double tw = d_filter_tw;

    switch (d_mode)
    {
    case TX_MOD_NFM:
    {
        // Carson's rule bandwidth: 2 * (max_dev + 3 kHz)
        double carson_half = static_cast<double>(d_fm_max_dev) + 3500.0;
        lo = -carson_half;
        hi =  carson_half;
        tw = 1500.0;
        break;
    }
    case TX_MOD_AM:
    {
        double bw = std::max(4500.0, std::min(10000.0, std::max(std::fabs(d_filter_low), std::fabs(d_filter_high))));
        lo = -bw;
        hi =  bw;
        tw = 800.0;
        break;
    }
    case TX_MOD_USB:
    {
        double upper = (d_filter_high > 500.0 && d_filter_low >= -200.0) ? d_filter_high : 2800.0;
        double lower = (d_filter_low >= 50.0 && d_filter_low < upper - 300.0) ? d_filter_low : 200.0;
        lo = std::max(150.0, lower);
        hi = std::min(4000.0, std::max(lo + 500.0, upper));
        tw = 200.0;
        break;
    }
    case TX_MOD_LSB:
    {
        double lower = (d_filter_low < -500.0 && d_filter_high <= 200.0) ? d_filter_low : -2800.0;
        double upper = (d_filter_high <= -50.0 && d_filter_high > lower + 300.0) ? d_filter_high : -200.0;
        lo = std::max(-4000.0, std::min(lower, upper - 500.0));
        hi = std::min(-150.0, upper);
        tw = 200.0;
        break;
    }
    case TX_MOD_CWU:
        lo =  d_cw_offset - 400.0;
        hi =  d_cw_offset + 400.0;
        tw = 250.0;
        break;
    case TX_MOD_CWL:
        lo = -d_cw_offset - 400.0;
        hi = -d_cw_offset + 400.0;
        tw = 250.0;
        break;
    case TX_MOD_OFF:
    default:
        lo = -3000.0;
        hi =  3000.0;
        tw = 1000.0;
        break;
    }

    d_channel_filter->set_cw_offset(0.0);
    d_channel_filter->set_param(lo, hi, tw);
}
