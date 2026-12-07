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
#include <gnuradio/analog/frequency_modulator_fc.h>
#include <gnuradio/analog/rail_ff.h>
#include <gnuradio/analog/sig_source.h>
#include <gnuradio/blocks/add_const_ff.h>
#include <gnuradio/blocks/add_blk.h>
#include <gnuradio/blocks/conjugate_cc.h>
#include <gnuradio/blocks/float_to_complex.h>
#include <gnuradio/blocks/multiply_const.h>
#include <gnuradio/blocks/null_sink.h>
#include <gnuradio/filter/fir_filter_blk.h>
#include <gnuradio/filter/firdes.h>
#include <gnuradio/filter/hilbert_fc.h>
#if GNURADIO_VERSION < 0x030900
#include <gnuradio/filter/rational_resampler_base.h>
typedef gr::filter::rational_resampler_base_ccf rational_resampler_ccf_t;
#else
#include <gnuradio/filter/rational_resampler.h>
typedef gr::filter::rational_resampler_ccf rational_resampler_ccf_t;
#endif
#include <gnuradio/filter/mmse_resampler_cc.h>
#include <gnuradio/io_signature.h>
#include <cmath>
#include <stdexcept>

#include "dsp/tx_modulator.h"

static unsigned int gcd_u(unsigned int a, unsigned int b)
{
    while (b != 0)
    {
        unsigned int t = b;
        b = a % b;
        a = t;
    }
    return a;
}

tx_modulator_sptr make_tx_modulator(tx_modulator::mode mode,
                                    double audio_rate,
                                    double rf_rate,
                                    double deviation_hz,
                                     double ctcss_freq,
                                     double ctcss_dev)
{
    return gnuradio::get_initial_sptr(
        new tx_modulator(mode, audio_rate, rf_rate, deviation_hz, ctcss_freq, ctcss_dev));
}

tx_modulator::tx_modulator(tx_modulator::mode mode,
                           double audio_rate,
                           double rf_rate,
                           double deviation_hz,
                           double ctcss_freq,
                           double ctcss_dev)
    : gr::hier_block2("tx_modulator",
                      gr::io_signature::make(1, 1, sizeof(float)),
                      gr::io_signature::make(1, 1, sizeof(gr_complex))),
      d_mode(mode),
      d_audio_rate(audio_rate),
      d_rf_rate(rf_rate),
      d_deviation_hz(deviation_hz),
      d_ctcss_freq(ctcss_freq),
      d_ctcss_dev(ctcss_dev)
{
    if (audio_rate < 8000.0 || rf_rate < audio_rate)
        throw std::runtime_error("tx_modulator: invalid sample rate");

    build_audio_filter();
    build_modulator();
    build_resampler();
}

tx_modulator::~tx_modulator()
{
}

void tx_modulator::build_audio_filter()
{
    double low = 300.0;
    double high;
    double transition = 1000.0;

    switch (d_mode)
    {
    case MODE_AM:
        high = 4000.0;
        break;
    case MODE_NFM:
        high = 3000.0;
        break;
    case MODE_USB:
    case MODE_LSB:
    default:
        high = 2700.0;
        break;
    }

    d_audio_taps = gr::filter::firdes::band_pass(1.0,
                                                 d_audio_rate,
                                                 low,
                                                 high,
                                                 transition,
                                                 gr::fft::window::WIN_HAMMING);

    auto bandpass = gr::filter::fir_filter_fff::make(1, d_audio_taps);
    auto limiter = gr::analog::rail_ff::make(-1.0f, 1.0f);

    connect(self(), 0, bandpass, 0);
    connect(bandpass, 0, limiter, 0);

    d_limiter = limiter;
}

void tx_modulator::build_modulator()
{
    switch (d_mode)
    {
    case MODE_AM:
    {
        /* Envelope: 0.5 + 0.5 * audio, i.e. 100% modulation depth with a
         * carrier at half scale so the envelope never exceeds 1.0. */
        auto depth = gr::blocks::multiply_const_ff::make(0.5f);
        auto carrier = gr::blocks::add_const_ff::make(0.5f);
        auto to_complex = gr::blocks::float_to_complex::make(1);

        connect(d_limiter, 0, depth, 0);
        connect(depth, 0, carrier, 0);
        connect(carrier, 0, to_complex, 0);

        d_mod_output = to_complex;
        break;
    }
    case MODE_NFM:
    {
        double sensitivity = 2.0 * M_PI * d_deviation_hz / d_audio_rate;
        auto fm = gr::analog::frequency_modulator_fc::make(sensitivity);

        if (d_ctcss_freq > 0.0)
        {
            float ampl = (float)(d_ctcss_dev / d_deviation_hz);
            auto tone = gr::analog::sig_source_f::make(d_audio_rate, gr::analog::GR_SIN_WAVE, d_ctcss_freq, ampl, 0.0f);
            auto sum = gr::blocks::add_ff::make(1);
            connect(d_limiter, 0, sum, 0);
            connect(tone, 0, sum, 1);
            connect(sum, 0, fm, 0);
        }
        else
            connect(d_limiter, 0, fm, 0);

        d_mod_output = fm;
        break;
    }
    case MODE_USB:
    case MODE_LSB:
    {
        auto hilbert = gr::filter::hilbert_fc::make(101, gr::fft::window::WIN_HAMMING);

        connect(d_limiter, 0, hilbert, 0);
        d_mod_output = hilbert;

        if (d_mode == MODE_LSB)
        {
            auto conjugate = gr::blocks::conjugate_cc::make();
            connect(hilbert, 0, conjugate, 0);
            d_mod_output = conjugate;
        }
        break;
    }
    case MODE_CW:
    default:
    {
        // Keyed carrier, audio ignored.
        auto mute = gr::blocks::null_sink::make(sizeof(float));
        connect(d_limiter, 0, mute, 0);
        auto carrier = gr::analog::sig_source_c::make(
            d_audio_rate, gr::analog::GR_CONST_WAVE, 0.0, 0.5, 0.0);
        d_mod_output = carrier;
        break;
    }
    }
}

void tx_modulator::build_resampler()
{
    /* The resampler runs at the RF (sink) rate, so its filter must pass the
     * modulated signal, not just the audio band. */
    double cutoff;
    double transition;

    switch (d_mode)
    {
    case MODE_AM:
        cutoff = 6000.0;
        transition = 12000.0;
        break;
    case MODE_NFM:
        cutoff = 10000.0;
        transition = 16000.0;
        break;
    case MODE_USB:
    case MODE_LSB:
    default:
        cutoff = 4000.0;
        transition = 12000.0;
        break;
    }

    /* Resample in two stages: audio -> 2.4 MSPS, then 2.4 MSPS -> the rate
     * the hardware actually reported. Both ratios stay small, which keeps
     * enough taps per polyphase branch. A single 48 kHz -> 2.5 MSPS
     * resampler would have a 625:12 ratio and only about one tap per
     * branch, which destroys the phase of an FM signal. */
    const double base_rate = 2400000.0;
    unsigned int audio = (unsigned int)std::llround(d_audio_rate);
    unsigned int base = (unsigned int)std::llround(base_rate);
    unsigned int rf = (unsigned int)std::llround(d_rf_rate);

    unsigned int divisor1 = gcd_u(audio, base);
    unsigned int interp1 = base / divisor1;
    unsigned int decim1 = audio / divisor1;

    if (interp1 > 4096 || decim1 > 4096)
        throw std::runtime_error("tx_modulator: audio and base rates are not commensurate");

    d_resamp_taps = gr::filter::firdes::low_pass((double)interp1,
                                                 base_rate,
                                                 cutoff,
                                                 transition,
                                                 gr::fft::window::WIN_HAMMING);

    auto resampler1 = rational_resampler_ccf_t::make(interp1,
                                                     decim1,
                                                     d_resamp_taps);

    connect(d_mod_output, 0, resampler1, 0);

    if (base == rf)
    {
        connect(resampler1, 0, self(), 0);
        return;
    }

    unsigned int divisor2 = gcd_u(base, rf);
    unsigned int interp2 = rf / divisor2;
    unsigned int decim2 = base / divisor2;

    if (interp2 <= 4096 && decim2 <= 4096)
    {
        d_resamp2_taps = gr::filter::firdes::low_pass((double)interp2,
                                                      d_rf_rate,
                                                      cutoff,
                                                      transition,
                                                      gr::fft::window::WIN_HAMMING);

        auto resampler2 = rational_resampler_ccf_t::make(interp2,
                                                         decim2,
                                                         d_resamp2_taps);

        connect(resampler1, 0, resampler2, 0);
        connect(resampler2, 0, self(), 0);
        return;
    }

    // Odd clocks need MMSE, not a huge rational ratio.
    double frac = d_rf_rate / base_rate;

    auto arb = gr::filter::mmse_resampler_cc::make(0.0, (float)frac);

    connect(resampler1, 0, arb, 0);
    connect(arb, 0, self(), 0);
}
