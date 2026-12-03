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
#ifndef TX_BASEBAND_H
#define TX_BASEBAND_H

#include "dsp/tx_modulator.h"

#include <gnuradio/filter/pfb_arb_resampler_ccf.h>
#include <gnuradio/hier_block2.h>

#include <cstddef>
#include <vector>

class tx_baseband;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<tx_baseband> tx_baseband_sptr;
#else
typedef std::shared_ptr<tx_baseband> tx_baseband_sptr;
#endif

tx_baseband_sptr make_tx_baseband(tx_modulation mode,
                                  double output_rate,
                                  double am_depth = 0.5,
                                  double nfm_deviation = 5000.0);

class tx_baseband : public gr::hier_block2
{
    friend tx_baseband_sptr make_tx_baseband(tx_modulation,
                                             double,
                                             double,
                                             double);

public:
    static constexpr double modulation_rate = 48000.0;

    ~tx_baseband() override;

    double output_rate() const;
    double resampling_ratio() const;

    /**
     * Number of zero-valued 48 kHz input samples required after the final
     * payload sample to drain the causal software DSP before dekey.
     *
     * Device/driver-specific padding is deliberately outside this contract.
     */
    std::size_t drain_input_samples() const;

protected:
    tx_baseband(tx_modulation mode,
                double output_rate,
                double am_depth,
                double nfm_deviation);

private:
    static constexpr unsigned int pfb_filter_size = 32U;

    double d_output_rate;
    tx_modulator_sptr d_modulator;
    gr::filter::pfb_arb_resampler_ccf::sptr d_resampler;
    std::vector<float> d_resampler_taps;
    std::size_t d_resampler_history;
};

#endif // TX_BASEBAND_H
