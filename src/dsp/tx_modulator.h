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
#ifndef TX_MODULATOR_H
#define TX_MODULATOR_H

#include <gnuradio/gr_complex.h>
#include <gnuradio/sync_block.h>

#include <cstddef>
#include <vector>

enum class tx_modulation
{
    am,
    usb,
    lsb,
    nfm
};

class tx_modulator;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<tx_modulator> tx_modulator_sptr;
#else
typedef std::shared_ptr<tx_modulator> tx_modulator_sptr;
#endif

tx_modulator_sptr make_tx_modulator(tx_modulation mode,
                                    double sample_rate,
                                    double am_depth = 0.5,
                                    double nfm_deviation = 5000.0);

class tx_modulator : public gr::sync_block
{
    friend tx_modulator_sptr make_tx_modulator(tx_modulation,
                                               double,
                                               double,
                                               double);

protected:
    tx_modulator(tx_modulation mode,
                 double sample_rate,
                 double am_depth,
                 double nfm_deviation);

public:
    ~tx_modulator() override;

    int work(int noutput_items,
             gr_vector_const_void_star& input_items,
             gr_vector_void_star& output_items) override;

    std::size_t ssb_group_delay() const;
    std::size_t flush_input_samples() const;

private:
    static constexpr std::size_t SSB_TAPS = 257;

    tx_modulation d_mode;
    double d_sample_rate;
    double d_am_depth;
    double d_am_scale;
    double d_nfm_sensitivity;
    double d_phase;

    std::vector<float> d_hilbert_taps;
    std::vector<float> d_history;
    std::size_t d_history_pos;

    static float sanitize_audio(float sample);
    void initialize_hilbert();
    gr_complex modulate_ssb(float sample, bool upper);
};

#endif // TX_MODULATOR_H
