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

#include <gnuradio/basic_block.h>
#include <gnuradio/fft/window.h>
#include <gnuradio/hier_block2.h>
#include <memory>
#include <vector>

class tx_modulator;
#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<tx_modulator> tx_modulator_sptr;
#else
typedef std::shared_ptr<tx_modulator> tx_modulator_sptr;
#endif

/*! \brief Audio to complex baseband modulator for transmit.
 *  \ingroup DSP
 *
 * The modulator takes a mono audio stream (typically 48 kHz) and produces a
 * complex baseband stream at the requested RF sample rate. Supported modes
 * are AM, narrowband FM, USB and LSB.
 *
 * Audio is band-limited and limited to [-1, 1] before modulation, so the
 * configured FM deviation or AM modulation depth can never be exceeded.
 */
class tx_modulator : public gr::hier_block2
{
public:
    /*! Modulation modes. */
    enum mode {
        MODE_AM = 0,   /*!< Amplitude modulation. */
        MODE_NFM = 1,  /*!< Narrowband FM. */
        MODE_USB = 2,  /*!< Upper sideband. */
        MODE_LSB = 3,  /*!< Lower sideband. */
        MODE_CW = 4    /*!< Continuous wave carrier. */
    };

    tx_modulator(mode mode, double audio_rate, double rf_rate, double deviation_hz, double ctcss_freq = 0.0, double ctcss_dev = 500.0);
    ~tx_modulator() override;

    mode get_mode() const { return d_mode; }

private:
    mode                d_mode;
    double              d_audio_rate;
    double              d_rf_rate;
    double              d_deviation_hz;
    double              d_ctcss_freq;
    double              d_ctcss_dev;

    std::vector<float>    d_audio_taps;
    std::vector<float>    d_resamp_taps;
    std::vector<float>    d_resamp2_taps;
    gr::basic_block_sptr  d_limiter;
    gr::basic_block_sptr  d_mod_output;

    void build_audio_filter();
    void build_modulator();
    void build_resampler();
};

/*! \brief Create a new tx_modulator.
 *  \param mode Modulation mode.
 *  \param audio_rate Audio sample rate in Hz.
 *  \param rf_rate RF (sink) sample rate in Hz.
 *  \param deviation_hz Maximum FM deviation in Hz (NFM only).
 */
tx_modulator_sptr make_tx_modulator(tx_modulator::mode mode,
                                    double audio_rate,
                                    double rf_rate,
                                    double deviation_hz = 5000.0,
                                    double ctcss_freq = 0.0,
                                    double ctcss_dev = 500.0);
