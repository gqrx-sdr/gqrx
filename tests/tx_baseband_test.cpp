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
#include "dsp/tx_baseband.h"
#include "test_check.h"
#include "tx_dsp_reference.h"

#include <gnuradio/blocks/vector_sink.h>
#include <gnuradio/blocks/vector_source.h>
#include <gnuradio/top_block.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{
constexpr double AUDIO_RATE = tx_baseband::modulation_rate;

struct baseband_run
{
    std::vector<gr_complex> samples;
    std::size_t drain_samples;
};

baseband_run run_drained_baseband(double output_rate,
                                  tx_modulation mode,
                                  std::vector<float> audio)
{
    auto top = gr::make_top_block("tx_baseband_test");
    auto baseband = make_tx_baseband(mode, output_rate);
    const std::size_t drain = baseband->drain_input_samples();
    audio.insert(audio.end(), drain, 0.0f);

    auto source = gr::blocks::vector_source_f::make(audio, false);
    auto sink = gr::blocks::vector_sink_c::make();

    top->connect(source, 0, baseband, 0);
    top->connect(baseband, 0, sink, 0);
    top->run();

    baseband_run result;
    result.samples = sink->data();
    result.drain_samples = drain;
    return result;
}

void test_invalid_rates()
{
    for (double rate : {
             0.0,
             -1.0,
             47999.0,
             std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::quiet_NaN()})
    {
        bool threw = false;
        try
        {
            (void)make_tx_baseband(tx_modulation::usb, rate);
        }
        catch (const std::invalid_argument &)
        {
            threw = true;
        }
        TEST_CHECK(threw);
    }
}

void test_drain_budget()
{
    auto am_48 = make_tx_baseband(tx_modulation::am, 48000.0);
    auto usb_48 = make_tx_baseband(tx_modulation::usb, 48000.0);
    auto am_96 = make_tx_baseband(tx_modulation::am, 96000.0);
    auto usb_96 = make_tx_baseband(tx_modulation::usb, 96000.0);

    TEST_CHECK(am_48->drain_input_samples() == 0U);
    TEST_CHECK(usb_48->drain_input_samples() == 257U);
    TEST_CHECK(am_96->drain_input_samples() > 0U);
    TEST_CHECK(usb_96->drain_input_samples() ==
               am_96->drain_input_samples() + 257U);
}

void test_rate(double output_rate)
{
    constexpr std::size_t payload_samples = 9600;
    const auto audio =
        tx_dsp_reference::sine(AUDIO_RATE, 1000.0, 0.5, payload_samples);
    const auto result =
        run_drained_baseband(output_rate, tx_modulation::usb, audio);
    const auto &output = result.samples;

    const double ratio = output_rate / AUDIO_RATE;
    const std::size_t nominal_payload_output =
        static_cast<std::size_t>(
            std::floor(static_cast<double>(payload_samples) * ratio));
    const double nominal_total_output =
        static_cast<double>(payload_samples + result.drain_samples) * ratio;

    // The derived drain must be long enough that the scheduler cannot finish
    // before one full payload-duration of output has been produced.
    TEST_CHECK(output.size() >= nominal_payload_output);
    TEST_CHECK(static_cast<double>(output.size()) <=
               nominal_total_output + 64.0);

    const std::size_t analysis_begin = nominal_payload_output / 4U;
    const std::size_t analysis_end = nominal_payload_output * 3U / 4U;
    TEST_CHECK(output.size() > analysis_end);
    const std::vector<gr_complex> usable(
        output.begin() + analysis_begin,
        output.begin() + analysis_end);

    const double wanted =
        tx_dsp_reference::tone_power(usable, output_rate, 1000.0);
    const double unwanted =
        tx_dsp_reference::tone_power(usable, output_rate, -1000.0);
    const double carrier =
        tx_dsp_reference::tone_power(usable, output_rate, 0.0);
    const double sideband =
        tx_dsp_reference::suppression_db(wanted, unwanted);
    const double carrier_suppression =
        tx_dsp_reference::suppression_db(wanted, carrier);

    TEST_CHECK(sideband >= 40.0);
    TEST_CHECK(carrier_suppression >= 40.0);

    const double final_magnitude =
        output.empty() ? std::numeric_limits<double>::infinity()
                       : static_cast<double>(std::abs(output.back()));

    std::cout << "rate_hz=" << output_rate
              << " drain_input_samples=" << result.drain_samples
              << " output_samples=" << output.size()
              << " nominal_payload_output=" << nominal_payload_output
              << " nominal_total_output=" << nominal_total_output
              << " sideband_suppression_db=" << sideband
              << " carrier_suppression_db=" << carrier_suppression
              << " final_magnitude=" << final_magnitude
              << "\n";

    TEST_CHECK(final_magnitude <= 0.001);
}

void test_end_marker(double output_rate)
{
    constexpr std::size_t payload_samples = 4096;
    std::vector<float> audio(payload_samples, 0.0f);
    audio.back() = 1.0f;

    const auto result =
        run_drained_baseband(output_rate, tx_modulation::usb, audio);
    const auto &output = result.samples;
    const double ratio = output_rate / AUDIO_RATE;
    const std::size_t nominal_payload_output =
        static_cast<std::size_t>(
            std::floor(static_cast<double>(payload_samples) * ratio));

    TEST_CHECK(output.size() > nominal_payload_output);

    double post_boundary_energy = 0.0;
    for (std::size_t i = nominal_payload_output; i < output.size(); ++i)
        post_boundary_energy +=
            static_cast<double>(std::norm(output[i]));

    // The final payload sample drives a causal 257-tap SSB filter. A correct
    // drain must expose payload-dependent samples after the nominal boundary;
    // merely producing enough zero samples would not prove that the payload
    // tail survived.
    TEST_CHECK(post_boundary_energy > 1.0e-8);

    const double final_magnitude =
        static_cast<double>(std::abs(output.back()));
    TEST_CHECK(final_magnitude <= 0.001);

    std::cout << "end_marker_rate_hz=" << output_rate
              << " drain_input_samples=" << result.drain_samples
              << " nominal_payload_output=" << nominal_payload_output
              << " output_samples=" << output.size()
              << " post_boundary_energy=" << post_boundary_energy
              << " final_magnitude=" << final_magnitude
              << "\n";
}


void test_epoch_isolation(double output_rate)
{
    constexpr std::size_t payload_samples = 8192;
    const auto first_audio =
        tx_dsp_reference::sine(AUDIO_RATE, 700.0, 0.5, payload_samples);
    const auto second_audio =
        tx_dsp_reference::sine(AUDIO_RATE, 1800.0, 0.5, payload_samples);

    // Each call constructs a fresh top block and fresh TX baseband chain.
    // The second epoch must therefore be sample-identical to an independent
    // control run of the same payload, regardless of the first epoch.
    const auto first =
        run_drained_baseband(output_rate, tx_modulation::usb, first_audio);
    const auto second =
        run_drained_baseband(output_rate, tx_modulation::usb, second_audio);
    const auto control =
        run_drained_baseband(output_rate, tx_modulation::usb, second_audio);

    TEST_CHECK(!first.samples.empty());

    const std::size_t payload_output = static_cast<std::size_t>(
        std::floor(static_cast<double>(payload_samples) *
                   output_rate / AUDIO_RATE));
    const std::size_t begin = payload_output / 4U;
    const std::size_t end = payload_output * 3U / 4U;
    TEST_CHECK(second.samples.size() > end);
    TEST_CHECK(control.samples.size() > end);

    // GNU Radio's finite PFB scheduling can expose one extra terminal sample
    // at high interpolation ratios even for identical fresh graphs. That tail
    // count is not epoch state. Require equal payload-middle samples exactly,
    // permit at most one terminal-sample count difference, and retain the
    // independent stale-tone suppression check below.
    TEST_CHECK(second.samples.size() + 1U >= control.samples.size());
    TEST_CHECK(control.samples.size() + 1U >= second.samples.size());
    TEST_CHECK(std::equal(
        second.samples.begin() + begin,
        second.samples.begin() + end,
        control.samples.begin() + begin));

    const std::vector<gr_complex> usable(
        second.samples.begin() + begin,
        second.samples.begin() + end);
    const double wanted =
        tx_dsp_reference::tone_power(usable, output_rate, 1800.0);
    const double stale =
        tx_dsp_reference::tone_power(usable, output_rate, 700.0);
    const double stale_suppression =
        tx_dsp_reference::suppression_db(wanted, stale);
    TEST_CHECK(stale_suppression >= 40.0);

    std::cout << "epoch_isolation_rate_hz=" << output_rate
              << " samples=" << second.samples.size()
              << " stale_700hz_suppression_db=" << stale_suppression
              << "\n";
}

} // namespace

int main()
{
    test_invalid_rates();
    test_drain_budget();

    for (double rate : {48000.0, 96000.0, 480000.0, 1920000.0, 2400000.0})
    {
        test_rate(rate);
        test_end_marker(rate);
        test_epoch_isolation(rate);
    }

    std::cout << "tx baseband drain/rate tests: PASS\n";
    return 0;
}
