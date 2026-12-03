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
#include "applications/gqrx/tx_graph_session.h"

#include <gnuradio/filter/firdes.h>

#include <cmath>
#include <exception>
#include <stdexcept>
#include <vector>

tx_graph_session::tx_graph_session()
    : d_top_block(),
      d_sink(),
      d_audio_state(),
      d_audio_source(),
      d_mic_gain(),
      d_voice_filter(),
      d_voice_filter_history(0U),
      d_baseband(),
      d_running(false)
{
}

tx_graph_session::~tx_graph_session()
{
    std::string ignored;
    abort(ignored);
    release();
}

bool tx_graph_session::map_mode(tx_settings::mode mode,
                                tx_modulation &mapped,
                                std::string &error)
{
    switch (mode)
    {
    case tx_settings::mode::am:
        mapped = tx_modulation::am;
        return true;
    case tx_settings::mode::usb:
        mapped = tx_modulation::usb;
        return true;
    case tx_settings::mode::lsb:
        mapped = tx_modulation::lsb;
        return true;
    case tx_settings::mode::nfm:
        mapped = tx_modulation::nfm;
        return true;
    }

    error = "unsupported TX modulation mode";
    return false;
}

bool tx_graph_session::build(const tx_settings &settings,
                             double actual_output_rate,
                             const gr::basic_block_sptr &sink,
                             const tx_audio_epoch_state_sptr &audio_state,
                             std::string &error)
{
    error.clear();

    if (d_top_block || d_running)
    {
        error = "TX graph build requested while an epoch already exists";
        return false;
    }
    if (!sink)
    {
        error = "TX graph requires an acquired sink block";
        return false;
    }
    if (!audio_state)
    {
        error = "TX graph requires an audio epoch";
        return false;
    }
    if (!(actual_output_rate > 0.0) || !std::isfinite(actual_output_rate))
    {
        error = "TX graph output rate must be finite and positive";
        return false;
    }
    if (std::abs(settings.audio_rate - tx_baseband::modulation_rate) > 1.0e-9)
    {
        error = "TX graph currently requires 48 kHz audio";
        return false;
    }

    tx_settings applied = settings;
    applied.sample_rate = actual_output_rate;
    if (!applied.validate(error))
        return false;

    tx_modulation mode = tx_modulation::nfm;
    if (!map_mode(settings.modulation, mode, error))
        return false;

    try
    {
        d_top_block = gr::make_top_block("gqrx_tx");
        d_sink = sink;
        d_audio_state = audio_state;
        d_audio_source = make_tx_audio_source(d_audio_state);
        d_mic_gain = gr::blocks::multiply_const_ff::make(
            static_cast<float>(settings.mic_gain));

        // Enforce the same finite voice passband used by settings validation.
        // Keeping this FIR inside the per-PTT graph gives every epoch fresh
        // filter history, and its history is included in the software drain.
        const std::vector<float> voice_taps = gr::filter::firdes::band_pass(
            1.0,
            settings.audio_rate,
            settings.voice_low_hz,
            settings.voice_high_hz,
            tx_settings::voice_transition_hz);
        if (voice_taps.empty())
            throw std::runtime_error("TX voice filter returned no taps");
        d_voice_filter = gr::filter::fir_filter_fff::make(1, voice_taps);
        d_voice_filter_history =
            voice_taps.size() > 1U ? voice_taps.size() - 1U : 0U;

        d_baseband = make_tx_baseband(
            mode,
            actual_output_rate,
            settings.am_depth,
            settings.nfm_deviation_hz);

        d_top_block->connect(d_audio_source, 0, d_mic_gain, 0);
        d_top_block->connect(d_mic_gain, 0, d_voice_filter, 0);
        d_top_block->connect(d_voice_filter, 0, d_baseband, 0);
        d_top_block->connect(d_baseband, 0, d_sink, 0);
    }
    catch (const std::exception &exception)
    {
        error = std::string("TX graph construction failed: ") + exception.what();
        release();
        return false;
    }
    catch (...)
    {
        error = "TX graph construction failed with a non-standard exception";
        release();
        return false;
    }

    return true;
}

bool tx_graph_session::start(std::string &error)
{
    error.clear();

    if (!d_top_block || !d_audio_state || !d_voice_filter ||
        !d_baseband || !d_sink)
    {
        error = "TX graph start requested before build";
        return false;
    }
    if (d_running)
        return true;

    // Once start() is attempted, conservatively require stop()/wait()
    // cleanup even if GNU Radio throws. A start exception can occur after
    // scheduler side effects; leaving d_running false would make abort() skip
    // cleanup and could incorrectly treat the TX graph as definitely stopped.
    d_running = true;
    try
    {
        d_top_block->start();
        return true;
    }
    catch (const std::exception &exception)
    {
        error = std::string("TX graph start failed: ") + exception.what();
    }
    catch (...)
    {
        error = "TX graph start failed with a non-standard exception";
    }

    // Keep d_running true so tx_transition's failure cleanup must call abort().
    return false;
}

bool tx_graph_session::finish(std::string &error)
{
    error.clear();

    if (!d_top_block || !d_audio_state || !d_baseband)
    {
        error = "TX graph finish requested before build";
        return false;
    }
    if (!d_running)
    {
        error = "TX graph finish requested while not running";
        return false;
    }

    try
    {
        // Drain every finite DSP stage in this epoch, including the voice
        // FIR history and the modulation/resampler history.
        d_audio_state->request_drain(drain_input_samples());
        d_top_block->wait();
        d_running = false;

        if (d_audio_state->current_phase() !=
            tx_audio_epoch_state::phase::drained)
        {
            error = "TX graph ended before the software drain completed";
            return false;
        }
    }
    catch (const std::exception &exception)
    {
        error = std::string("TX graph finish failed: ") + exception.what();
        return false;
    }
    catch (...)
    {
        error = "TX graph finish failed with a non-standard exception";
        return false;
    }

    return true;
}

bool tx_graph_session::abort(std::string &error)
{
    error.clear();

    if (!d_top_block || !d_running)
        return true;

    try
    {
        d_top_block->stop();
        d_top_block->wait();
        d_running = false;
        return true;
    }
    catch (const std::exception &exception)
    {
        error = std::string("TX graph abort failed: ") + exception.what();
    }
    catch (...)
    {
        error = "TX graph abort failed with a non-standard exception";
    }

    return false;
}

void tx_graph_session::release()
{
    if (d_running)
        return;

    d_baseband.reset();
    d_voice_filter.reset();
    d_voice_filter_history = 0U;
    d_mic_gain.reset();
    d_audio_source.reset();
    d_audio_state.reset();
    d_sink.reset();
    d_top_block.reset();
}

bool tx_graph_session::built() const
{
    return static_cast<bool>(d_top_block);
}

bool tx_graph_session::running() const
{
    return d_running;
}

std::size_t tx_graph_session::drain_input_samples() const
{
    return d_baseband
        ? d_voice_filter_history + d_baseband->drain_input_samples()
        : 0U;
}

tx_audio_epoch_state_sptr tx_graph_session::audio_state() const
{
    return d_audio_state;
}
