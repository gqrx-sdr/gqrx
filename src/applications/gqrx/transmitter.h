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
#ifndef TRANSMITTER_H
#define TRANSMITTER_H

#include <gnuradio/basic_block.h>
#include <gnuradio/blocks/rotator_cc.h>
#include <gnuradio/top_block.h>
#include <osmosdr/sink.h>
#include <map>
#include <string>
#include <vector>

#include "applications/gqrx/tx_device_support.h"
#include "dsp/resampler_xx.h"
#include "dsp/tx_modulator.h"
#include "qtgui/dockinputctl.h"

/**
 * @brief Top-level GNU Radio transmitter controller.
 *
 * Uses a dedicated GNU Radio top_block decoupled from receiver so RX performance
 * and stability are completely unaffected when TX is idle or disabled.
 * Opens microphone capture and the osmosdr::sink stream only during active PTT
 * to prevent background mic capture, USB contention on half-duplex SDRs (HackRF),
 * and continuous LO carrier leakage on full-duplex SDRs (USRP, PlutoSDR, LimeSDR, bladeRF).
 */
class transmitter
{
public:
    enum status {
        STATUS_OK    = 0,
        STATUS_ERROR = 1
    };

    transmitter();
    ~transmitter();

    /** Configure SDR device string and user TX-enable preference. */
    bool configure_device(const std::string &rx_devstr,
                          const std::string &tx_override_devstr,
                          bool user_tx_enabled);

    void set_user_enabled(bool enabled);
    bool is_user_enabled() const { return d_user_enabled; }

    bool is_device_supported() const { return d_profile.supported && d_backend_ok; }
    bool is_tx_available() const { return d_user_enabled && is_device_supported(); }
    bool is_half_duplex() const { return d_profile.half_duplex; }
    bool is_transmitting() const { return d_transmitting; }
    std::string get_driver_name() const { return d_profile.driver; }
    std::string get_device_string() const { return d_devstr; }

    void set_audio_input_device(const std::string &audio_dev);
    std::string get_audio_input_device() const { return d_audio_dev; }

    /** Start or stop RF transmission (PTT). */
    status start_tx(std::string *err_out = nullptr);
    void   stop_tx();

    status set_rf_freq(double freq_hz);
    double get_rf_freq() const { return d_rf_freq; }

    status set_sample_rate(double rate);
    double get_sample_rate() const { return d_tx_rate; }

    void   set_freq_corr(double ppm);
    void   set_analog_bandwidth(double bw_hz);
    void   set_antenna(const std::string &antenna);
    std::vector<std::string> get_antennas() const { return d_antennas; }

    /* Hardware TX gain stages + normalized [0..1] RF power control */
    gain_list_t get_gain_stages() const { return d_gain_stages; }
    status      set_gain(const std::string &name, double value);
    double      get_gain(const std::string &name) const;

    void   set_rf_power(float power_0_to_1);
    float  get_rf_power() const { return d_rf_power; }

    void   set_mic_gain_db(float gain_db);
    float  get_mic_gain_db() const { return d_mod->get_mic_gain_db(); }

    /* Mode, filter, tone, and CW controls */
    void        set_mode(tx_mod_mode mode);
    tx_mod_mode get_mode() const { return d_mod->get_mode(); }
    static tx_mod_mode map_rx_mode_to_tx(int rxopt_mode_idx);

    void   set_filter(double low, double high, double trans_width);
    void   set_cw_offset(double offset_hz);
    void   set_fm_max_dev(float max_dev_hz);
    void   set_fm_preemph(double tau_sec);

    void   set_tone_mode(tx_tone_mode mode);
    void   set_ctcss_freq(float tone_hz);
    void   set_dcs_code(int octal_code, bool inverted = false);
    void   set_input_source(tx_input_source src);
    tx_input_source get_input_source() const { return d_input_source; }

    void   set_cw_wpm(int wpm);
    void   send_cw_text(const std::string &text);
    void   clear_cw_text();
    bool   is_cw_sending() const { return d_mod->is_cw_sending(); }

    /* Live telemetry */
    float       get_mic_level_dbfs() const { return d_mod->get_mic_level_dbfs(); }
    float       get_alc_reduction_db() const { return d_mod->get_alc_reduction_db(); }
    float       get_output_level_dbfs() const { return d_mod->get_output_level_dbfs(); }
    std::string get_hw_telemetry_text() const;

private:
    void populate_default_stages_for_profile();
    void probe_full_duplex_capabilities();
    void apply_sink_parameters();
    void update_lo_tuning();
    gr::basic_block_sptr create_audio_source();

private:
    static constexpr float AUDIO_RATE = 48000.0f;
    static constexpr float QUAD_RATE  = 96000.0f;

    bool                d_user_enabled;
    bool                d_backend_ok;
    bool                d_transmitting;
    std::string         d_devstr;
    std::string         d_audio_dev;
    tx_device_profile   d_profile;

    double              d_rf_freq;
    double              d_tx_rate;
    double              d_lo_offset;
    double              d_freq_corr_ppm;
    double              d_analog_bw;
    std::string         d_antenna;
    float               d_rf_power;
    tx_input_source     d_input_source;

    gain_list_t                     d_gain_stages;
    std::map<std::string, double>   d_gain_values;
    std::vector<std::string>        d_antennas;

    gr::top_block_sptr              d_tb;
    gr::basic_block_sptr            d_audio_src;
    tx_modulator_sptr               d_mod;
    resampler_cc_sptr               d_iq_resamp;
    gr::blocks::rotator_cc::sptr    d_rotator;
    osmosdr::sink::sptr             d_sink;
};

#endif // TRANSMITTER_H
