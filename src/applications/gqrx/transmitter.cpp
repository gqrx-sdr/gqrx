/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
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
#include <QDebug>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "applications/gqrx/transmitter.h"

const double transmitter::TX_RATE = 2400000.0;

transmitter::transmitter()
    : d_running(false),
      d_sample_rate(TX_RATE),
      d_level(-120.0f)
{
}

transmitter::~transmitter()
{
    stop();
}

bool transmitter::start(const std::string &device,
                       tx_modulator::mode mode,
                       double freq_hz,
                       double rf_gain_db,
                       float drive,
                       float mic_gain_db,
                       gr::basic_block_sptr audio_input,
                       float ctcss_freq)
{
    if (d_running)
        stop();

    if (device.empty())
        throw std::runtime_error("No SDR device selected for transmit");

    try
    {
        snk = osmosdr::sink::make(device);
        if (!snk)
            throw std::runtime_error("Failed to create the SDR transmit sink");

        double actual_rate = snk->set_sample_rate(TX_RATE);
        if (actual_rate <= 0.0)
            throw std::runtime_error("The SDR did not accept a TX sample rate");

        /* Prefer a rate that is an integer multiple of the audio rate: ask
         * the device for it and keep whatever it reports. When the hardware
         * can honour the request the second resampler stage is trivial or
         * absent (2.4 MSPS is exactly 50:1 from 48 kHz audio). */
        double snapped_rate = std::round(actual_rate / (double)AUDIO_RATE) * AUDIO_RATE;
        if (snapped_rate > 0.0 && snapped_rate != actual_rate)
        {
            double reported_rate = snk->set_sample_rate(snapped_rate);
            if (reported_rate > 0.0)
                actual_rate = reported_rate;
        }

        /* Use the rate the hardware actually reports. tx_modulator resamples
         * audio -> 2.4 MSPS -> that rate, so a device that insists on
         * 2.5 MSPS does not leave the flow graph and the device clock
         * slightly apart. */
        d_sample_rate = actual_rate;

        snk->set_center_freq(freq_hz);

        try
        {
            osmosdr::gain_range_t gain_range = snk->get_gain_range();
            if (gain_range.stop() > gain_range.start())
            {
                rf_gain_db = std::max(gain_range.start(),
                                      std::min(gain_range.stop(), rf_gain_db));
                snk->set_gain(rf_gain_db);
            }
        }
        catch (std::exception &e)
        {
            qWarning() << "Unable to set TX gain:" << e.what();
        }

        if (audio_input)
            audio_src = audio_input;
        else
            audio_src = gr::audio::source::make(AUDIO_RATE, "", true);

        float mic_amplitude = std::pow(10.0f, mic_gain_db / 20.0f);
        mic_gain = gr::blocks::multiply_const_ff::make(mic_amplitude);

        modulator = make_tx_modulator(mode, AUDIO_RATE, d_sample_rate, 5000.0, ctcss_freq);

        float drive_amplitude = std::max(0.0f, std::min(1.0f, drive));
        drive_gain = gr::blocks::multiply_const_cc::make(drive_amplitude);

        /* Exponential average of |x|^2 across the last ~40 ms at 2.4 MSPS,
         * so the UI meter does not follow individual audio samples. */
        probe = gr::analog::probe_avg_mag_sqrd_c::make(0.0, 1e-5);

        tb = gr::make_top_block("gqrx tx");
        tb->connect(audio_src, 0, mic_gain, 0);
        tb->connect(mic_gain, 0, modulator, 0);
        tb->connect(modulator, 0, drive_gain, 0);
        tb->connect(drive_gain, 0, snk, 0);
        tb->connect(drive_gain, 0, probe, 0);

        d_level = -120.0f;
        tb->start();
        d_running = true;
    }
    catch (...)
    {
        stop();
        throw;
    }

    return true;
}

void transmitter::stop()
{
    if (tb)
    {
        if (d_running)
            tb->stop();
        tb->wait();
    }

    d_running = false;
    tb.reset();
    snk.reset();
    audio_src.reset();
    mic_gain.reset();
    modulator.reset();
    drive_gain.reset();
    probe.reset();
    d_level = -120.0f;
}

void transmitter::set_frequency(double freq_hz)
{
    if (snk)
        snk->set_center_freq(freq_hz);
}

void transmitter::set_drive(float drive)
{
    if (drive_gain)
        drive_gain->set_k(std::max(0.0f, std::min(1.0f, drive)));
}

void transmitter::set_mic_gain(float gain_db)
{
    if (mic_gain)
        mic_gain->set_k(std::pow(10.0f, gain_db / 20.0f));
}

void transmitter::set_rf_gain(double gain_db)
{
    if (!snk)
        return;

    try
    {
        osmosdr::gain_range_t gain_range = snk->get_gain_range();
        if (gain_range.stop() > gain_range.start())
        {
            gain_db = std::max(gain_range.start(),
                               std::min(gain_range.stop(), gain_db));
            snk->set_gain(gain_db);
        }
    }
    catch (std::exception &e)
    {
        qWarning() << "Unable to set TX gain:" << e.what();
    }
}

double transmitter::get_rf_gain() const
{
    if (!snk)
        return 0.0;

    try
    {
        return snk->get_gain();
    }
    catch (std::exception &e)
    {
        qWarning() << "Unable to read TX gain:" << e.what();
        return 0.0;
    }
}

bool transmitter::get_rf_gain_range(double *start, double *stop, double *step)
{
    if (!snk || !start || !stop || !step)
        return false;

    try
    {
        osmosdr::gain_range_t range = snk->get_gain_range();
        if (range.stop() <= range.start())
            return false;

        *start = range.start();
        *stop = range.stop();
        *step = range.step();
        return true;
    }
    catch (std::exception &e)
    {
        qWarning() << "Unable to read TX gain range:" << e.what();
        return false;
    }
}

float transmitter::get_level_dbfs() const
{
    if (!probe)
        return -120.0f;

    float level = probe->level();
    if (level <= 0.0f)
        return -120.0f;

    return 10.0f * std::log10(level);
}
