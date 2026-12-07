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
#pragma once

#include <gnuradio/audio/source.h>
#include <gnuradio/basic_block.h>
#include <gnuradio/blocks/complex_to_mag_squared.h>
#include <gnuradio/blocks/multiply_const.h>
#include <gnuradio/blocks/probe_signal.h>
#include <gnuradio/top_block.h>
#include <osmosdr/sink.h>
#include <string>

#include "dsp/tx_modulator.h"

/*! \brief Transmit chain.
 *
 * Owns a separate GNU Radio top block containing the microphone source, the
 * tx_modulator, the drive and microphone gain stages, and an osmosdr sink.
 * The chain is created when PTT is pressed and torn down when it is released,
 * so the SDR device is only held by the transmitter while transmitting.
 */
class transmitter
{
public:
    explicit transmitter();
    ~transmitter();

    /*! Start transmitting. Throws std::runtime_error on failure.
     *
     * audio_input is an optional float source used instead of the microphone;
     * it exists so the complete chain can be tested without audio hardware.
     */
    bool start(const std::string &device,
               tx_modulator::mode mode,
               double freq_hz,
               double rf_gain_db,
               float drive,
               float mic_gain_db,
               gr::basic_block_sptr audio_input = nullptr);

    void stop();
    bool is_running() const { return d_running; }

    void set_frequency(double freq_hz);
    void set_drive(float drive);
    void set_mic_gain(float gain_db);
    void set_rf_gain(double gain_db);

    double get_rf_gain() const;
    bool   get_rf_gain_range(double *start, double *stop, double *step);
    double get_sample_rate() const { return d_sample_rate; }

    /*! Last baseband TX level in dBFS. */
    float get_level_dbfs() const;

private:
    gr::top_block_sptr tb;
    osmosdr::sink::sptr snk;
    gr::basic_block_sptr audio_src;
    gr::blocks::multiply_const_ff::sptr mic_gain;
    tx_modulator_sptr modulator;
    gr::blocks::multiply_const_cc::sptr drive_gain;
    gr::blocks::complex_to_mag_squared::sptr mag_sq;
    gr::blocks::probe_signal_f::sptr probe;

    bool   d_running;
    double d_sample_rate;
    float  d_level;

    static const int    AUDIO_RATE = 48000;
    static const double TX_RATE;
};
