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
#include "test_check.h"

#include <gnuradio/blocks/vector_sink.h>
#include <gnuradio/gr_complex.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

static tx_settings base_settings()
{
    tx_settings settings;
    settings.modulation = tx_settings::mode::nfm;
    settings.frequency_hz = 145000000.0;
    settings.sample_rate = 96000.0;
    settings.audio_rate = 48000.0;
    settings.tx_gain = 0.25;
    settings.mic_gain = 0.5;
    settings.nfm_deviation_hz = 2500.0;
    return settings;
}

static std::vector<float> audio(double hz, std::size_t count)
{
    const double pi = 3.141592653589793238462643383279502884;
    std::vector<float> values(count);
    for (std::size_t i = 0; i < count; ++i)
        values[i] = 0.25f * std::sin(
            static_cast<float>(2.0 * pi * hz * i / 48000.0));
    return values;
}

static double tone_power(const std::vector<gr_complex> &samples,
                         double sample_rate,
                         double frequency,
                         std::size_t start,
                         std::size_t count)
{
    const double pi = 3.141592653589793238462643383279502884;
    TEST_CHECK(start + count <= samples.size());

    gr_complex accumulator(0.0f, 0.0f);
    for (std::size_t i = 0; i < count; ++i)
    {
        const double phase =
            -2.0 * pi * frequency * static_cast<double>(i) / sample_rate;
        const gr_complex oscillator(
            static_cast<float>(std::cos(phase)),
            static_cast<float>(std::sin(phase)));
        accumulator += samples[start + i] * oscillator;
    }

    const double magnitude =
        static_cast<double>(std::abs(accumulator)) /
        static_cast<double>(count);
    return magnitude * magnitude;
}

static std::vector<gr_complex> render_with_settings(
    const std::vector<float> &input,
    const tx_settings &settings)
{
    tx_graph_session graph;
    const auto state = make_tx_audio_epoch_state(8192U, 32U);
    TEST_CHECK(state->push(input.data(), input.size()) == input.size());
    TEST_CHECK(state->wait_for_prefill(std::chrono::milliseconds(0)));

    const auto sink = gr::blocks::vector_sink_c::make();
    std::string error;
    TEST_CHECK(graph.build(settings, 96000.0, sink, state, error));
    TEST_CHECK(error.empty());
    TEST_CHECK(graph.built());
    TEST_CHECK(graph.drain_input_samples() > 0U);

    // The graph-level budget must include more than the baseband's own
    // modulation/resampler history; otherwise the voice FIR would be cut off
    // at dekey.
    const auto baseband_only = make_tx_baseband(
        settings.modulation == tx_settings::mode::am ? tx_modulation::am :
        settings.modulation == tx_settings::mode::usb ? tx_modulation::usb :
        settings.modulation == tx_settings::mode::lsb ? tx_modulation::lsb :
                                                        tx_modulation::nfm,
        96000.0,
        settings.am_depth,
        settings.nfm_deviation_hz);
    TEST_CHECK(graph.drain_input_samples() >
               baseband_only->drain_input_samples());

    // Make the software graph finite before starting it. A vector sink does
    // not pace the scheduler like real hardware and would otherwise consume
    // underflow silence as fast as the CPU can produce it.
    TEST_CHECK(state->request_drain(graph.drain_input_samples()));

    TEST_CHECK(graph.start(error));
    TEST_CHECK(graph.running());
    TEST_CHECK(graph.finish(error));
    TEST_CHECK(!graph.running());
    TEST_CHECK(state->current_phase() == tx_audio_epoch_state::phase::drained);

    const std::vector<gr_complex> out = sink->data();
    TEST_CHECK(!out.empty());

    graph.release();
    TEST_CHECK(!graph.built());
    return out;
}

static std::vector<gr_complex> render(const std::vector<float> &input)
{
    return render_with_settings(input, base_settings());
}

static void test_build_contract()
{
    tx_graph_session graph;
    std::string error;
    const auto state = make_tx_audio_epoch_state(1024U, 1U);
    const auto sink = gr::blocks::vector_sink_c::make();

    tx_settings settings = base_settings();
    settings.audio_rate = 44100.0;
    TEST_CHECK(!graph.build(settings, 96000.0, sink, state, error));
    TEST_CHECK(error.find("48 kHz") != std::string::npos);

    settings = base_settings();
    TEST_CHECK(!graph.build(settings, 0.0, sink, state, error));
    TEST_CHECK(error.find("output rate") != std::string::npos);

    TEST_CHECK(!graph.build(settings, 96000.0, gr::basic_block_sptr(), state, error));
    TEST_CHECK(error.find("sink") != std::string::npos);
}

static void test_microphone_gain_is_applied()
{
    std::vector<float> input(4096U, 0.0f);
    const double pi = 3.141592653589793238462643383279502884;
    for (std::size_t i = 0; i < input.size(); ++i)
        input[i] = 0.8f * std::sin(
            static_cast<float>(2.0 * pi * 1000.0 * i / 48000.0));

    tx_settings full = base_settings();
    full.modulation = tx_settings::mode::am;
    full.sample_rate = 96000.0;
    full.mic_gain = 1.0;

    tx_settings half = full;
    half.mic_gain = 0.5;

    const auto out_full = render_with_settings(input, full);
    const auto out_half = render_with_settings(input, half);
    TEST_CHECK(!out_full.empty());
    TEST_CHECK(out_full.size() == out_half.size());

    // AM contains a DC carrier. Peak-to-peak over the complete finite graph is
    // dominated by resampler startup/tail transients that do not scale with
    // microphone gain. Measure the 1 kHz modulation component in a steady-state
    // window instead; power scales with gain squared, so amplitude is sqrt().
    const std::size_t start = 2500U;
    const std::size_t count = 3000U;
    TEST_CHECK(out_full.size() >= start + count);
    TEST_CHECK(out_half.size() >= start + count);

    const double full_power =
        tone_power(out_full, 96000.0, 1000.0, start, count);
    const double half_power =
        tone_power(out_half, 96000.0, 1000.0, start, count);
    TEST_CHECK(full_power > 0.0);
    TEST_CHECK(half_power > 0.0);

    const double ratio = std::sqrt(half_power / full_power);
    std::cout << "mic_gain_amplitude_ratio=" << ratio << "\n";
    TEST_CHECK(ratio > 0.45 && ratio < 0.55);
}

static void test_voice_passband_is_enforced()
{
    tx_settings settings = base_settings();
    settings.modulation = tx_settings::mode::usb;
    settings.mic_gain = 1.0;

    const auto in_band = render_with_settings(audio(1000.0, 4096U), settings);
    const auto out_of_band = render_with_settings(audio(8000.0, 4096U), settings);

    const std::size_t start = 3000U;
    const std::size_t count = 2500U;
    TEST_CHECK(in_band.size() >= start + count);
    TEST_CHECK(out_of_band.size() >= start + count);

    const double wanted =
        tone_power(in_band, 96000.0, 1000.0, start, count);
    const double rejected =
        tone_power(out_of_band, 96000.0, 8000.0, start, count);
    TEST_CHECK(wanted > 0.0);
    TEST_CHECK(rejected >= 0.0);

    const double suppression_db =
        10.0 * std::log10(
            wanted / std::max(rejected, 1.0e-30));
    TEST_CHECK(suppression_db >= 30.0);
}

static void test_epoch_isolation()
{
    const std::vector<float> first_audio = audio(700.0, 512U);
    const std::vector<float> second_audio = audio(1300.0, 512U);

    const std::vector<gr_complex> first = render(first_audio);
    const std::vector<gr_complex> second_after_first = render(second_audio);
    const std::vector<gr_complex> second_fresh = render(second_audio);

    TEST_CHECK(!first.empty());
    TEST_CHECK(second_after_first.size() == second_fresh.size());

    double max_error = 0.0;
    for (std::size_t i = 0; i < second_fresh.size(); ++i)
        max_error = std::max(
            max_error,
            static_cast<double>(std::abs(second_after_first[i] - second_fresh[i])));

    TEST_CHECK(max_error < 1.0e-6);
}

int main()
{
    test_build_contract();
    test_microphone_gain_is_applied();
    test_voice_passband_is_enforced();
    test_epoch_isolation();
    std::cout << "tx graph session tests: PASS\n";
    return 0;
}
