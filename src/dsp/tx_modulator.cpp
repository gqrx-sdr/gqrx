/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Gqrx contributors.
 *
 * Gqrx is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 */
#include "dsp/tx_modulator.h"

#include <gnuradio/io_signature.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
constexpr double PI = 3.141592653589793238462643383279502884;
}

tx_modulator_sptr make_tx_modulator(tx_modulation mode,
                                    double sample_rate,
                                    double am_depth,
                                    double nfm_deviation)
{
    return gnuradio::get_initial_sptr(
        new tx_modulator(mode, sample_rate, am_depth, nfm_deviation));
}

tx_modulator::tx_modulator(tx_modulation mode,
                           double sample_rate,
                           double am_depth,
                           double nfm_deviation)
    : gr::sync_block("tx_modulator",
                     gr::io_signature::make(1, 1, sizeof(float)),
                     gr::io_signature::make(1, 1, sizeof(gr_complex))),
      d_mode(mode),
      d_sample_rate(sample_rate),
      d_am_depth(am_depth),
      d_am_scale(0.0),
      d_nfm_sensitivity(0.0),
      d_phase(0.0),
      d_hilbert_taps(SSB_TAPS, 0.0f),
      d_history(SSB_TAPS, 0.0f),
      d_history_pos(0)
{
    if (!(sample_rate > 0.0) || !std::isfinite(sample_rate))
        throw std::invalid_argument("TX sample rate must be finite and positive");

    // Keep construction aligned with tx_settings::validate(): parameters that
    // are irrelevant to the selected mode must not turn a successful,
    // side-effect-free preflight into a deterministic post-acquisition graph
    // failure.
    switch (d_mode)
    {
    case tx_modulation::am:
        if (!(am_depth > 0.0 && am_depth < 1.0) || !std::isfinite(am_depth))
            throw std::invalid_argument("AM depth must be finite and in (0, 1)");
        d_am_scale = 1.0 / (1.0 + d_am_depth);
        break;

    case tx_modulation::nfm:
        if (!(nfm_deviation > 0.0) || !std::isfinite(nfm_deviation) ||
            nfm_deviation >= sample_rate / 2.0)
            throw std::invalid_argument(
                "NFM deviation must be finite, positive, and below Nyquist");
        d_nfm_sensitivity = 2.0 * PI * nfm_deviation / d_sample_rate;
        break;

    case tx_modulation::usb:
    case tx_modulation::lsb:
        break;

    default:
        throw std::invalid_argument("unsupported TX modulation mode");
    }

    initialize_hilbert();
}

tx_modulator::~tx_modulator() = default;

std::size_t tx_modulator::ssb_group_delay() const
{
    return (SSB_TAPS - 1U) / 2U;
}

std::size_t tx_modulator::flush_input_samples() const
{
    if (d_mode == tx_modulation::usb || d_mode == tx_modulation::lsb)
        return SSB_TAPS;
    return 0U;
}

float tx_modulator::sanitize_audio(float sample)
{
    if (!std::isfinite(sample))
        return 0.0f;
    return std::max(-1.0f, std::min(1.0f, sample));
}

void tx_modulator::initialize_hilbert()
{
    const std::size_t midpoint = (SSB_TAPS - 1U) / 2U;
    for (std::size_t n = 0; n < SSB_TAPS; ++n)
    {
        const long k = static_cast<long>(n) - static_cast<long>(midpoint);
        if (k != 0 && (std::abs(k) % 2) == 1)
        {
            const double ideal = 2.0 / (PI * static_cast<double>(k));
            const double window =
                0.54 - 0.46 * std::cos(2.0 * PI * static_cast<double>(n) /
                                      static_cast<double>(SSB_TAPS - 1U));
            d_hilbert_taps[n] = static_cast<float>(ideal * window);
        }
    }
}

gr_complex tx_modulator::modulate_ssb(float sample, bool upper)
{
    d_history[d_history_pos] = sample;

    const std::size_t delay = ssb_group_delay();
    const std::size_t delayed_index =
        (d_history_pos + SSB_TAPS - delay) % SSB_TAPS;
    const float delayed = d_history[delayed_index];

    double quadrature = 0.0;
    for (std::size_t n = 0; n < SSB_TAPS; ++n)
    {
        const std::size_t index =
            (d_history_pos + SSB_TAPS - n) % SSB_TAPS;
        quadrature += static_cast<double>(d_hilbert_taps[n]) *
                      static_cast<double>(d_history[index]);
    }

    d_history_pos = (d_history_pos + 1U) % SSB_TAPS;
    const float q = static_cast<float>(quadrature);
    return gr_complex(delayed, upper ? q : -q);
}

int tx_modulator::work(int noutput_items,
                       gr_vector_const_void_star& input_items,
                       gr_vector_void_star& output_items)
{
    const float *in = static_cast<const float *>(input_items[0]);
    gr_complex *out = static_cast<gr_complex *>(output_items[0]);

    for (int i = 0; i < noutput_items; ++i)
    {
        const float sample = sanitize_audio(in[i]);

        switch (d_mode)
        {
        case tx_modulation::am:
        {
            const double envelope =
                (1.0 + d_am_depth * static_cast<double>(sample)) * d_am_scale;
            out[i] = gr_complex(static_cast<float>(envelope), 0.0f);
            break;
        }
        case tx_modulation::usb:
            out[i] = modulate_ssb(sample, true);
            break;
        case tx_modulation::lsb:
            out[i] = modulate_ssb(sample, false);
            break;
        case tx_modulation::nfm:
            d_phase = std::remainder(
                d_phase + d_nfm_sensitivity * static_cast<double>(sample),
                2.0 * PI);
            out[i] = gr_complex(static_cast<float>(std::cos(d_phase)),
                                static_cast<float>(std::sin(d_phase)));
            break;
        }
    }

    return noutput_items;
}
