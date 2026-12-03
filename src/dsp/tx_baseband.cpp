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
#include "dsp/tx_baseband.h"

#include <gnuradio/filter/firdes.h>
#include <gnuradio/io_signature.h>

#include <cmath>
#include <stdexcept>

tx_baseband_sptr make_tx_baseband(tx_modulation mode,
                                  double output_rate,
                                  double am_depth,
                                  double nfm_deviation)
{
    return gnuradio::get_initial_sptr(
        new tx_baseband(mode, output_rate, am_depth, nfm_deviation));
}

tx_baseband::tx_baseband(tx_modulation mode,
                         double output_rate,
                         double am_depth,
                         double nfm_deviation)
    : gr::hier_block2("tx_baseband",
                      gr::io_signature::make(1, 1, sizeof(float)),
                      gr::io_signature::make(1, 1, sizeof(gr_complex))),
      d_output_rate(output_rate),
      d_modulator(),
      d_resampler(),
      d_resampler_taps(),
      d_resampler_history(0U)
{
    if (!std::isfinite(output_rate) || output_rate < modulation_rate)
        throw std::invalid_argument(
            "TX output sample rate must be finite and at least 48 kHz");

    d_modulator =
        make_tx_modulator(mode, modulation_rate, am_depth, nfm_deviation);

    connect(self(), 0, d_modulator, 0);

    if (output_rate == modulation_rate)
    {
        connect(d_modulator, 0, self(), 0);
        return;
    }

    const float ratio =
        static_cast<float>(output_rate / modulation_rate);
    const float cutoff = 0.4f;
    const float transition = 0.2f;

    d_resampler_taps = gr::filter::firdes::low_pass(
        static_cast<double>(pfb_filter_size),
        static_cast<double>(pfb_filter_size),
        static_cast<double>(cutoff),
        static_cast<double>(transition));

    d_resampler = gr::filter::pfb_arb_resampler_ccf::make(
        ratio, d_resampler_taps, pfb_filter_size);

    // Gqrx's receiver resampler requests a 4096-item output multiple for
    // continuous-stream throughput. GNU Radio 3.10 also gives the PFB a
    // natural output multiple at construction time. Neither constraint is a
    // correctness requirement, and both can delay finite PTT completion.
    // Allow the scheduler to choose any output count for this TX-only path;
    // the actual filter history below is then the only DSP drain budget.
    d_resampler->set_output_multiple(1);

    d_resampler_history =
        static_cast<std::size_t>(d_resampler->taps_per_filter());

    connect(d_modulator, 0, d_resampler, 0);
    connect(d_resampler, 0, self(), 0);
}

tx_baseband::~tx_baseband() = default;

double tx_baseband::output_rate() const
{
    return d_output_rate;
}

double tx_baseband::resampling_ratio() const
{
    return d_output_rate / modulation_rate;
}

std::size_t tx_baseband::drain_input_samples() const
{
    std::size_t drain = d_modulator->flush_input_samples();
    if (d_resampler_history > 0U)
        drain += d_resampler_history - 1U;
    return drain;
}
