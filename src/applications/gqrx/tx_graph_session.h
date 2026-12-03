/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * This file is part of Gqrx.
 *
 * Gqrx is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */
#ifndef TX_GRAPH_SESSION_H
#define TX_GRAPH_SESSION_H

#include "applications/gqrx/tx_settings.h"
#include "dsp/tx_audio_epoch.h"
#include "dsp/tx_baseband.h"

#include <gnuradio/basic_block.h>
#include <gnuradio/blocks/multiply_const.h>
#include <gnuradio/filter/fir_filter_blk.h>
#include <gnuradio/top_block.h>

#include <cstddef>
#include <string>

/**
 * One finite GNU Radio TX graph for exactly one PTT epoch.
 *
 * The graph never opens hardware itself. It connects to the exact sink block
 * already owned and validated by tx_sink_session. A fresh graph/baseband is
 * required for each epoch so software filter history cannot leak across PTT.
 */
class tx_graph_session
{
public:
    tx_graph_session();
    ~tx_graph_session();

    bool build(const tx_settings &settings,
               double actual_output_rate,
               const gr::basic_block_sptr &sink,
               const tx_audio_epoch_state_sptr &audio_state,
               std::string &error);

    bool start(std::string &error);

    /**
     * Append the baseband's deterministic zero tail and wait for the finite
     * source to reach WORK_DONE. On success all software DSP for this epoch
     * has completed. Hardware/driver queue drain remains a physical concern.
     */
    bool finish(std::string &error);

    /** Emergency graph stop for failure cleanup; does not claim tail drain. */
    bool abort(std::string &error);

    void release();

    bool built() const;
    bool running() const;
    std::size_t drain_input_samples() const;
    tx_audio_epoch_state_sptr audio_state() const;

private:
    static bool map_mode(tx_settings::mode mode,
                         tx_modulation &mapped,
                         std::string &error);

    gr::top_block_sptr d_top_block;
    gr::basic_block_sptr d_sink;
    tx_audio_epoch_state_sptr d_audio_state;
    tx_audio_source_sptr d_audio_source;
    gr::blocks::multiply_const_ff::sptr d_mic_gain;
    gr::filter::fir_filter_fff::sptr d_voice_filter;
    std::size_t d_voice_filter_history;
    tx_baseband_sptr d_baseband;
    bool d_running;
};

#endif // TX_GRAPH_SESSION_H
