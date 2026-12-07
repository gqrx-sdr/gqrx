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
#ifndef TX_MODULATOR_H
#define TX_MODULATOR_H

#include <gnuradio/filter/fir_filter_blk.h>
#include <gnuradio/hier_block2.h>
#include <gnuradio/sync_block.h>
#include <string>
#include <vector>

#include "dsp/resampler_xx.h"
#include "dsp/rx_filter.h"

class tx_modulator;
class tx_baseband_proc_cc;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<tx_modulator> tx_modulator_sptr;
typedef boost::shared_ptr<tx_baseband_proc_cc> tx_baseband_proc_cc_sptr;
#else
typedef std::shared_ptr<tx_modulator> tx_modulator_sptr;
typedef std::shared_ptr<tx_baseband_proc_cc> tx_baseband_proc_cc_sptr;
#endif

/**
 * @brief Supported transmitter modulation modes.
 */
enum tx_mod_mode {
    TX_MOD_OFF = 0,
    TX_MOD_AM  = 1,
    TX_MOD_NFM = 2,
    TX_MOD_LSB = 3,
    TX_MOD_USB = 4,
    TX_MOD_CWL = 5,
    TX_MOD_CWU = 6
};

/**
 * @brief Selectable audio / test excitation sources for the TX chain.
 */
enum tx_input_source {
    TX_INPUT_MIC      = 0, /*!< External microphone / audio input stream. */
    TX_INPUT_TONE_1K  = 1, /*!< Single 1000 Hz sine test tone. */
    TX_INPUT_TWO_TONE = 2, /*!< Non-harmonically related 700 Hz + 1900 Hz SSB two-tone test. */
    TX_INPUT_SILENCE  = 3  /*!< Zero modulation input. */
};

/**
 * @brief Sub-audible squelch encoding mode for NFM.
 */
enum tx_tone_mode {
    TX_TONE_OFF   = 0,
    TX_TONE_CTCSS = 1,
    TX_TONE_DCS   = 2
};

tx_modulator_sptr make_tx_modulator(float audio_rate = 48000.0f, float quad_rate = 96000.0f);

/**
 * @brief Multi-mode GNU Radio TX modulator (AM, NFM + CTCSS/DCS, LSB, USB, CW).
 * @ingroup DSP
 *
 * Accepts mono float audio at @p audio_rate (default 48 kHz) and produces
 * complex baseband I/Q samples at @p quad_rate (default 96 kHz, matching nbrx),
 * sharing Gqrx's rx_filter and resampler_xx building blocks.
 */
class tx_modulator : public gr::hier_block2
{
public:
    static const int NUM_CTCSS_TONES = 38;
    static const float CTCSS_TONES_HZ[NUM_CTCSS_TONES];

    static const int NUM_DCS_CODES = 83;
    static const int DCS_CODES_OCTAL[NUM_DCS_CODES];

    tx_modulator(float audio_rate, float quad_rate);
    ~tx_modulator() override;

    void set_mode(tx_mod_mode mode);
    tx_mod_mode get_mode() const { return d_mode; }

    void set_filter(double low, double high, double trans_width);
    void set_cw_offset(double offset_hz);
    double get_cw_offset() const { return d_cw_offset; }

    void set_mic_gain_db(float gain_db);
    float get_mic_gain_db() const { return d_mic_gain_db; }

    void set_rf_drive(float drive_0_to_1);
    float get_rf_drive() const { return d_rf_drive; }

    void set_fm_max_dev(float max_dev_hz);
    float get_fm_max_dev() const { return d_fm_max_dev; }

    void set_fm_preemph(double tau_sec);

    void set_am_mod_depth(float depth_0_to_1);

    void set_ctcss_freq(float tone_hz);
    void set_dcs_code(int octal_code, bool inverted = false);
    void set_tone_mode(tx_tone_mode mode);

    void set_input_source(tx_input_source src);
    void set_silence_flush(bool flush_zeros);

    void set_cw_wpm(int wpm);
    void queue_cw_text(const std::string &text);
    void clear_cw_text();
    bool is_cw_sending() const;

    /* Real-time telemetry (dBFS / dB / normalized power) */
    float get_mic_level_dbfs() const;
    float get_alc_reduction_db() const;
    float get_output_level_dbfs() const;

    /** Build a 23-bit Golay (23,12) DCS codeword from an octal DCS code (e.g. 23 for "023"). */
    static uint32_t build_dcs_golay_word(int octal_code, bool inverted = false);

private:
    void update_filter_for_mode();
    void rebuild_voice_bpf();

private:
    float           d_audio_rate;
    float           d_quad_rate;
    tx_mod_mode     d_mode;
    double          d_filter_low;
    double          d_filter_high;
    double          d_filter_tw;
    double          d_cw_offset;
    float           d_mic_gain_db;
    float           d_rf_drive;
    float           d_fm_max_dev;
    double          d_fm_tau;

    class audio_conditioner_ff;
#if GNURADIO_VERSION < 0x030900
    typedef boost::shared_ptr<audio_conditioner_ff> audio_conditioner_sptr;
#else
    typedef std::shared_ptr<audio_conditioner_ff> audio_conditioner_sptr;
#endif

    audio_conditioner_sptr                      d_audio_proc;
    gr::filter::fir_filter_fff::sptr            d_voice_bpf;
    resampler_ff_sptr                           d_audio_resamp;
    rx_filter_sptr                              d_channel_filter;
    tx_baseband_proc_cc_sptr                    d_post_proc;
    gr::basic_block_sptr                        d_env_clamp;
};

#endif // TX_MODULATOR_H
