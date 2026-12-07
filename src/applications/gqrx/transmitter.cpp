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
#include "applications/gqrx/transmitter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <gnuradio/io_signature.h>
#include <gnuradio/sync_block.h>
#include <osmosdr/ranges.h>
#include <sstream>
#include <thread>
#include <QDebug>

#include "qtgui/dockrxopt.h"

#ifdef WITH_PULSEAUDIO
#include "pulseaudio/pa_source.h"
#elif WITH_PORTAUDIO
#include "portaudio/portaudio_source.h"
#else
#include <gnuradio/audio/source.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace {

/**
 * Throttled zero-audio source used when transmitting synthesized tones/CW or
 * if opening the host microphone device fails on a headless system.
 */
class silent_audio_source_f : public gr::sync_block
{
public:
    explicit silent_audio_source_f(float sample_rate)
        : gr::sync_block("tx_silent_audio_source_f",
                         gr::io_signature::make(0, 0, 0),
                         gr::io_signature::make(1, 1, sizeof(float))),
          d_sample_rate(sample_rate)
    {
    }

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override
    {
        (void)input_items;
        int n = std::min<int>(noutput_items, 1024);
        float *out = static_cast<float *>(output_items[0]);
        std::fill(out, out + n, 0.0f);

        // Pace synthetic stream near real-time audio rate so SDR TX buffers stay bounded.
        int sleep_us = static_cast<int>((static_cast<double>(n) * 1.0e6) / static_cast<double>(d_sample_rate));
        if (sleep_us > 500)
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us / 2));

        return n;
    }

private:
    float d_sample_rate;
};

} // namespace

constexpr float transmitter::AUDIO_RATE;
constexpr float transmitter::QUAD_RATE;

transmitter::transmitter()
    : d_user_enabled(true),
      d_backend_ok(false),
      d_transmitting(false),
      d_profile{false, false, 0.0, 0.0, 0, 0, ""},
      d_rf_freq(144500000.0),
      d_tx_rate(1000000.0),
      d_lo_offset(200000.0),
      d_freq_corr_ppm(0.0),
      d_analog_bw(0.0),
      d_rf_power(0.80f),
      d_input_source(TX_INPUT_MIC)
{
    d_mod = make_tx_modulator(AUDIO_RATE, QUAD_RATE);
    d_mod->set_rf_drive(d_rf_power);
    d_iq_resamp = make_resampler_cc(static_cast<float>(d_tx_rate) / QUAD_RATE);
    d_rotator = gr::blocks::rotator_cc::make(0.0);
}

transmitter::~transmitter()
{
    stop_tx();
}

bool transmitter::configure_device(const std::string &rx_devstr,
                                   const std::string &tx_override_devstr,
                                   bool user_tx_enabled)
{
    stop_tx();

    d_user_enabled = user_tx_enabled;
    d_devstr = tx_override_devstr.empty() ? rx_devstr : tx_override_devstr;
    d_profile = get_tx_device_profile(d_devstr, true);
    d_gain_stages.clear();
    d_antennas.clear();

    if (!d_profile.supported)
    {
        d_backend_ok = false;
        return false;
    }

    d_backend_ok = true;
    d_tx_rate = d_profile.default_sample_rate;
    d_lo_offset = std::min(d_profile.default_lo_offset, 0.25 * d_tx_rate);
    populate_default_stages_for_profile();

    // On full-duplex devices when TX is enabled, query actual gain stages & antennas once
    // if hardware is reachable, without keeping the sink open during idle RX.
    if (d_user_enabled && !d_profile.half_duplex)
        probe_full_duplex_capabilities();

    return is_tx_available();
}

void transmitter::set_user_enabled(bool enabled)
{
    if (!enabled && d_transmitting)
        stop_tx();
    d_user_enabled = enabled;
}

void transmitter::set_audio_input_device(const std::string &audio_dev)
{
    d_audio_dev = audio_dev;
}

void transmitter::populate_default_stages_for_profile()
{
    d_gain_stages.clear();
    if (d_profile.driver == "hackrf")
    {
        // Standard gr-osmosdr hackrf_sink_c gain stages (cannot open sink while RX holds USB).
        double if_val = d_gain_values.count("IF") ? d_gain_values["IF"] : 24.0;
        double rf_val = d_gain_values.count("RF") ? d_gain_values["RF"] : 0.0;
        d_gain_stages.push_back(gain_t{"IF", if_val, 0.0, 47.0, 1.0});
        d_gain_stages.push_back(gain_t{"RF", rf_val, 0.0, 14.0, 14.0});
        d_gain_values["IF"] = if_val;
        d_gain_values["RF"] = rf_val;
    }
    else if (d_profile.driver == "plutosdr")
    {
        double pga_val = d_gain_values.count("PGA") ? d_gain_values["PGA"] : 65.0;
        d_gain_stages.push_back(gain_t{"PGA", pga_val, 0.0, 89.0, 1.0});
        d_gain_values["PGA"] = pga_val;
    }
    else if (d_profile.driver == "uhd")
    {
        double pga_val = d_gain_values.count("PGA") ? d_gain_values["PGA"] : 50.0;
        d_gain_stages.push_back(gain_t{"PGA", pga_val, 0.0, 89.75, 0.25});
        d_gain_values["PGA"] = pga_val;
    }
    else if (d_profile.driver == "bladerf")
    {
        double v1 = d_gain_values.count("VGA1") ? d_gain_values["VGA1"] : -14.0;
        double v2 = d_gain_values.count("VGA2") ? d_gain_values["VGA2"] : 10.0;
        d_gain_stages.push_back(gain_t{"VGA1", v1, -35.0, -4.0, 1.0});
        d_gain_stages.push_back(gain_t{"VGA2", v2, 0.0, 25.0, 1.0});
        d_gain_values["VGA1"] = v1;
        d_gain_values["VGA2"] = v2;
    }
    else if (d_profile.driver == "lime")
    {
        double pad = d_gain_values.count("PAD") ? d_gain_values["PAD"] : 35.0;
        d_gain_stages.push_back(gain_t{"PAD", pad, 0.0, 52.0, 1.0});
        d_gain_values["PAD"] = pad;
    }
}

void transmitter::probe_full_duplex_capabilities()
{
    try
    {
        osmosdr::sink::sptr probe = osmosdr::sink::make(d_devstr);
        if (!probe || probe->get_num_channels() == 0)
        {
            d_backend_ok = false;
            return;
        }

        d_antennas = probe->get_antennas();
        std::vector<std::string> names = probe->get_gain_names();
        if (!names.empty())
        {
            d_gain_stages.clear();
            for (const std::string &name : names)
            {
                osmosdr::gain_range_t grange = probe->get_gain_range(name);
                double start = grange.start();
                double stop = grange.stop();
                double step = grange.step() > 0.0 ? grange.step() : 1.0;
                double val = d_gain_values.count(name)
                    ? std::max(start, std::min(stop, d_gain_values[name]))
                    : (start + 0.6 * (stop - start));
                d_gain_stages.push_back(gain_t{name, val, start, stop, step});
                d_gain_values[name] = val;
            }
        }
        probe.reset();
    }
    catch (std::exception &e)
    {
        qWarning() << "TX capability probe failed for" << d_devstr.c_str() << ":" << e.what();
        // Keep profile defaults if device was temporarily busy; start_tx will report hard errors.
    }
}

gr::basic_block_sptr transmitter::create_audio_source()
{
    if (d_input_source != TX_INPUT_MIC)
    {
        return gnuradio::get_initial_sptr(new silent_audio_source_f(AUDIO_RATE));
    }

    try
    {
#ifdef WITH_PULSEAUDIO
        return make_pa_source(d_audio_dev, static_cast<int>(AUDIO_RATE), 1, "GQRX", "TX Audio Input");
#elif WITH_PORTAUDIO
        return make_portaudio_source(d_audio_dev, static_cast<int>(AUDIO_RATE), "GQRX", "TX Audio Input");
#else
        return gr::audio::source::make(static_cast<int>(AUDIO_RATE), d_audio_dev, true);
#endif
    }
    catch (std::exception &e)
    {
        qWarning() << "Failed to open TX audio input, falling back to silent source:" << e.what();
        return gnuradio::get_initial_sptr(new silent_audio_source_f(AUDIO_RATE));
    }
}

transmitter::status transmitter::start_tx(std::string *err_out)
{
    if (d_transmitting)
        return STATUS_OK;

    if (!is_tx_available())
    {
        if (err_out)
            *err_out = "Transmit is disabled or not supported by the current SDR device.";
        return STATUS_ERROR;
    }

    if (d_mod->get_mode() == TX_MOD_OFF)
    {
        if (err_out)
            *err_out = "Select AM, NFM, LSB, USB, or CW mode before transmitting.";
        return STATUS_ERROR;
    }

    try
    {
        d_sink = osmosdr::sink::make(d_devstr);
        if (!d_sink || d_sink->get_num_channels() == 0)
        {
            d_sink.reset();
            if (err_out)
                *err_out = "gr-osmosdr sink opened 0 TX channels for device.";
            return STATUS_ERROR;
        }

        // Refresh actual hardware gain stage definitions now that sink is open
        std::vector<std::string> hw_gains = d_sink->get_gain_names();
        if (!hw_gains.empty())
        {
            d_gain_stages.clear();
            for (const std::string &gname : hw_gains)
            {
                osmosdr::gain_range_t rng = d_sink->get_gain_range(gname);
                double start = rng.start();
                double stop = rng.stop();
                double step = rng.step() > 0.0 ? rng.step() : 1.0;
                double val = d_gain_values.count(gname)
                    ? std::max(start, std::min(stop, d_gain_values[gname]))
                    : (start + 0.6 * (stop - start));
                d_gain_stages.push_back(gain_t{gname, val, start, stop, step});
                d_gain_values[gname] = val;
            }
        }
        d_antennas = d_sink->get_antennas();

        apply_sink_parameters();

        d_iq_resamp = make_resampler_cc(static_cast<float>(d_tx_rate) / QUAD_RATE);
        update_lo_tuning();

        d_audio_src = create_audio_source();
        d_tb = gr::make_top_block("gqrx_tx");

        d_mod->set_silence_flush(d_profile.lead_silence_ms > 0);
        d_tb->connect(d_audio_src, 0, d_mod, 0);
        d_tb->connect(d_mod, 0, d_iq_resamp, 0);
        d_tb->connect(d_iq_resamp, 0, d_rotator, 0);
        d_tb->connect(d_rotator, 0, d_sink, 0);

        d_tb->start();
        d_transmitting = true;

        if (d_profile.lead_silence_ms > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(d_profile.lead_silence_ms));
            d_mod->set_silence_flush(false);
        }

        return STATUS_OK;
    }
    catch (std::exception &e)
    {
        qWarning() << "Failed to start transmitter:" << e.what();
        if (err_out)
            *err_out = e.what();
        d_transmitting = false;
        if (d_tb)
        {
            d_tb->stop();
            d_tb->wait();
            d_tb.reset();
        }
        d_sink.reset();
        d_audio_src.reset();
        return STATUS_ERROR;
    }
}

void transmitter::stop_tx()
{
    if (!d_transmitting)
        return;

    // Flush trailing zeros through the hardware FIFO before stopping the sink so
    // buffered tail samples do not burst out on the next PTT activation.
    d_mod->set_silence_flush(true);
    if (d_profile.tail_silence_ms > 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(d_profile.tail_silence_ms));

    if (d_tb)
    {
        d_tb->stop();
        d_tb->wait();
        d_tb->disconnect_all();
        d_tb.reset();
    }

    d_sink.reset();
    d_audio_src.reset();
    d_mod->clear_cw_text();
    d_mod->set_silence_flush(false);
    d_transmitting = false;
}

void transmitter::apply_sink_parameters()
{
    if (!d_sink)
        return;

    // Clamp sample rate to hardware sink range if non-empty
    osmosdr::meta_range_t sr_range = d_sink->get_sample_rates();
    double target_rate = d_tx_rate;
    if (!sr_range.empty() && sr_range.start() < sr_range.stop())
    {
        target_rate = std::max(sr_range.start(), std::min(sr_range.stop(), target_rate));
    }
    double actual = d_sink->set_sample_rate(target_rate);
    if (actual > 0.0)
        d_tx_rate = actual;

    d_lo_offset = std::min(d_profile.default_lo_offset, 0.25 * d_tx_rate);

    if (d_freq_corr_ppm != 0.0)
        d_sink->set_freq_corr(d_freq_corr_ppm);

    if (d_analog_bw > 0.0)
        d_sink->set_bandwidth(d_analog_bw);
    else
        d_sink->set_bandwidth(std::max(1500000.0, 0.75 * d_tx_rate));

    if (!d_antenna.empty())
        d_sink->set_antenna(d_antenna);

    for (const auto &g : d_gain_stages)
        d_sink->set_gain(g.value, g.name);
}

void transmitter::update_lo_tuning()
{
    // Compensate CW sidetone offset so CW transmits zero-beat on the dial frequency.
    double cw_shift = 0.0;
    if (d_mod->get_mode() == TX_MOD_CWU)
        cw_shift = d_mod->get_cw_offset();
    else if (d_mod->get_mode() == TX_MOD_CWL)
        cw_shift = -d_mod->get_cw_offset();

    // Shift hardware TX LO by -d_lo_offset and digitally rotate baseband by +(d_lo_offset - cw_shift)
    // so hardware DC carrier leakage falls outside the transmitted passband.
    double phase_inc = 2.0 * M_PI * ((d_lo_offset - cw_shift) / d_tx_rate);
    d_rotator->set_phase_inc(phase_inc);
    if (d_sink)
        d_sink->set_center_freq(d_rf_freq - d_lo_offset);
}

transmitter::status transmitter::set_rf_freq(double freq_hz)
{
    if (freq_hz <= 0.0)
        return STATUS_ERROR;
    d_rf_freq = freq_hz;
    if (d_transmitting && d_sink)
        update_lo_tuning();
    return STATUS_OK;
}

transmitter::status transmitter::set_sample_rate(double rate)
{
    if (rate < 96000.0)
        return STATUS_ERROR;
    d_tx_rate = rate;
    d_lo_offset = std::min(d_profile.default_lo_offset, 0.25 * d_tx_rate);
    return STATUS_OK;
}

void transmitter::set_freq_corr(double ppm)
{
    d_freq_corr_ppm = ppm;
    if (d_transmitting && d_sink)
        d_sink->set_freq_corr(ppm);
}

void transmitter::set_analog_bandwidth(double bw_hz)
{
    d_analog_bw = bw_hz;
    if (d_transmitting && d_sink && bw_hz > 0.0)
        d_sink->set_bandwidth(bw_hz);
}

void transmitter::set_antenna(const std::string &antenna)
{
    d_antenna = antenna;
    if (d_transmitting && d_sink && !antenna.empty())
        d_sink->set_antenna(antenna);
}

transmitter::status transmitter::set_gain(const std::string &name, double value)
{
    d_gain_values[name] = value;
    for (auto &g : d_gain_stages)
    {
        if (g.name == name)
        {
            g.value = std::max(g.start, std::min(g.stop, value));
            d_gain_values[name] = g.value;
            if (d_transmitting && d_sink)
                d_sink->set_gain(g.value, name);
            return STATUS_OK;
        }
    }
    return STATUS_ERROR;
}

double transmitter::get_gain(const std::string &name) const
{
    auto it = d_gain_values.find(name);
    return (it != d_gain_values.end()) ? it->second : 0.0;
}

void transmitter::set_rf_power(float power_0_to_1)
{
    d_rf_power = std::max(0.0f, std::min(1.0f, power_0_to_1));
    d_mod->set_rf_drive(d_rf_power);
}

void transmitter::set_mic_gain_db(float gain_db)
{
    d_mod->set_mic_gain_db(gain_db);
}

void transmitter::set_mode(tx_mod_mode mode)
{
    if (mode == TX_MOD_OFF && d_transmitting)
        stop_tx();
    d_mod->set_mode(mode);
    if (d_transmitting && d_sink)
        update_lo_tuning();
}

tx_mod_mode transmitter::map_rx_mode_to_tx(int rxopt_mode_idx)
{
    switch (rxopt_mode_idx)
    {
    case DockRxOpt::MODE_AM:
    case DockRxOpt::MODE_AM_SYNC:
        return TX_MOD_AM;
    case DockRxOpt::MODE_NFM:
        return TX_MOD_NFM;
    case DockRxOpt::MODE_LSB:
        return TX_MOD_LSB;
    case DockRxOpt::MODE_USB:
        return TX_MOD_USB;
    case DockRxOpt::MODE_CWL:
        return TX_MOD_CWL;
    case DockRxOpt::MODE_CWU:
        return TX_MOD_CWU;
    default:
        return TX_MOD_OFF;
    }
}

void transmitter::set_filter(double low, double high, double trans_width)
{
    d_mod->set_filter(low, high, trans_width);
}

void transmitter::set_cw_offset(double offset_hz)
{
    d_mod->set_cw_offset(offset_hz);
    if (d_transmitting && d_sink)
        update_lo_tuning();
}

void transmitter::set_fm_max_dev(float max_dev_hz)
{
    d_mod->set_fm_max_dev(max_dev_hz);
}

void transmitter::set_fm_preemph(double tau_sec)
{
    d_mod->set_fm_preemph(tau_sec);
}

void transmitter::set_tone_mode(tx_tone_mode mode)
{
    d_mod->set_tone_mode(mode);
}

void transmitter::set_ctcss_freq(float tone_hz)
{
    d_mod->set_ctcss_freq(tone_hz);
}

void transmitter::set_dcs_code(int octal_code, bool inverted)
{
    d_mod->set_dcs_code(octal_code, inverted);
}

void transmitter::set_input_source(tx_input_source src)
{
    d_input_source = src;
    d_mod->set_input_source(src);
}

void transmitter::set_cw_wpm(int wpm)
{
    d_mod->set_cw_wpm(wpm);
}

void transmitter::send_cw_text(const std::string &text)
{
    d_mod->queue_cw_text(text);
}

void transmitter::clear_cw_text()
{
    d_mod->clear_cw_text();
}

std::string transmitter::get_hw_telemetry_text() const
{
    if (!d_transmitting)
        return "Standby";

    std::ostringstream oss;
    oss.setf(std::ios::fixed);
    oss.precision(1);
    oss << "Mic " << get_mic_level_dbfs() << " dBFS"
        << " | ALC " << get_alc_reduction_db() << " dB"
        << " | Out " << get_output_level_dbfs() << " dBFS";
    return oss.str();
}
