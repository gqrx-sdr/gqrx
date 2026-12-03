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
#include "dsp/tx_modulator.h"
#include "test_check.h"
#include "tx_dsp_reference.h"

#include <gnuradio/blocks/vector_sink.h>
#include <gnuradio/blocks/vector_source.h>
#include <gnuradio/top_block.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{
constexpr double SAMPLE_RATE = 48000.0;

std::vector<gr_complex> run_modulator(tx_modulation mode,
                                      const std::vector<float> &audio,
                                      double am_depth = 0.5,
                                      double nfm_deviation = 5000.0)
{
    auto top = gr::make_top_block("tx_modulator_test");
    auto source = gr::blocks::vector_source_f::make(audio, false);
    auto modulator =
        make_tx_modulator(mode, SAMPLE_RATE, am_depth, nfm_deviation);
    auto sink = gr::blocks::vector_sink_c::make();

    top->connect(source, 0, modulator, 0);
    top->connect(modulator, 0, sink, 0);
    top->run();

    return sink->data();
}

std::vector<gr_complex> settled(const std::vector<gr_complex> &samples)
{
    const std::size_t discard = 4096;
    TEST_CHECK(samples.size() > discard);
    return std::vector<gr_complex>(samples.begin() + discard, samples.end());
}


double occupied_bandwidth_99(const std::vector<gr_complex> &samples,
                             double sample_rate)
{
    const std::size_t count = 4800;
    TEST_CHECK(samples.size() >= count);

    std::vector<double> power(count, 0.0);
    double total = 0.0;
    for (std::size_t k = 0; k < count; ++k)
    {
        std::complex<double> accumulator(0.0, 0.0);
        for (std::size_t n = 0; n < count; ++n)
        {
            const double phase =
                -2.0 * tx_dsp_reference::pi *
                static_cast<double>(k * n) / static_cast<double>(count);
            accumulator += static_cast<std::complex<double>>(samples[n]) *
                           std::complex<double>(std::cos(phase),
                                                std::sin(phase));
        }
        power[k] = std::norm(accumulator);
        total += power[k];
    }
    TEST_CHECK(total > 0.0);

    const double bin_width = sample_rate / static_cast<double>(count);
    double accumulated = power[0];
    if (accumulated / total >= 0.99)
        return 0.0;

    for (std::size_t radius = 1; radius <= count / 2; ++radius)
    {
        accumulated += power[radius];
        if (radius != count / 2)
            accumulated += power[count - radius];

        if (accumulated / total >= 0.99)
            return 2.0 * static_cast<double>(radius) * bin_width;
    }

    return sample_rate;
}

void test_parameter_validation()
{
    bool threw = false;
    try
    {
        (void)make_tx_modulator(tx_modulation::am, 0.0);
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);

    threw = false;
    try
    {
        (void)make_tx_modulator(tx_modulation::am, SAMPLE_RATE, 1.0);
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);

    threw = false;
    try
    {
        (void)make_tx_modulator(tx_modulation::nfm, SAMPLE_RATE, 0.5,
                                SAMPLE_RATE / 2.0);
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);

    // Match tx_settings' mode-specific contract. Irrelevant controls may be
    // non-finite without making graph construction fail after TX acquisition.
    const double nan = std::numeric_limits<double>::quiet_NaN();

    threw = false;
    try
    {
        (void)make_tx_modulator(tx_modulation::am, SAMPLE_RATE, 0.5, nan);
    }
    catch (...)
    {
        threw = true;
    }
    TEST_CHECK(!threw);

    for (auto mode : {tx_modulation::usb, tx_modulation::lsb})
    {
        threw = false;
        try
        {
            (void)make_tx_modulator(mode, SAMPLE_RATE, nan, nan);
        }
        catch (...)
        {
            threw = true;
        }
        TEST_CHECK(!threw);
    }

    threw = false;
    try
    {
        (void)make_tx_modulator(tx_modulation::nfm, SAMPLE_RATE, nan, 5000.0);
    }
    catch (...)
    {
        threw = true;
    }
    TEST_CHECK(!threw);

    threw = false;
    try
    {
        (void)make_tx_modulator(
            static_cast<tx_modulation>(99), SAMPLE_RATE, 0.5, 5000.0);
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);
}

void test_am()
{
    const auto audio =
        tx_dsp_reference::sine(SAMPLE_RATE, 1000.0, 1.0, 48000);
    const auto output = run_modulator(tx_modulation::am, audio);

    const double depth = tx_dsp_reference::am_modulation_depth(output);
    const double peak = tx_dsp_reference::peak_magnitude(output);
    const double upper =
        tx_dsp_reference::tone_power(output, SAMPLE_RATE, 1000.0);
    const double lower =
        tx_dsp_reference::tone_power(output, SAMPLE_RATE, -1000.0);
    const double sideband_imbalance_db =
        std::abs(10.0 * std::log10(upper / lower));
    const double second_harmonic =
        tx_dsp_reference::tone_power(output, SAMPLE_RATE, 2000.0) +
        tx_dsp_reference::tone_power(output, SAMPLE_RATE, -2000.0);
    const double third_harmonic =
        tx_dsp_reference::tone_power(output, SAMPLE_RATE, 3000.0) +
        tx_dsp_reference::tone_power(output, SAMPLE_RATE, -3000.0);
    const double primary_sidebands = upper + lower;
    const double harmonic_distortion_db =
        10.0 * std::log10(
            std::max(second_harmonic + third_harmonic,
                     std::numeric_limits<double>::min()) /
            primary_sidebands);

    TEST_CHECK(std::abs(depth - 0.5) <= 0.01);
    TEST_CHECK(peak <= 1.001);
    TEST_CHECK(sideband_imbalance_db <= 0.2);
    TEST_CHECK(std::isfinite(harmonic_distortion_db));

    std::cout << "AM depth=" << depth
              << " peak=" << peak
              << " sideband_imbalance_db=" << sideband_imbalance_db
              << " harmonic_2_3_dbc=" << harmonic_distortion_db << "\n";

    const std::vector<float> hostile = {
        2.0f, -2.0f,
        std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()
    };
    const auto clipped = run_modulator(tx_modulation::am, hostile);
    for (const auto &sample : clipped)
    {
        TEST_CHECK(std::isfinite(sample.real()));
        TEST_CHECK(std::isfinite(sample.imag()));
        TEST_CHECK(std::abs(sample) <= 1.001f);
    }
}

void test_nfm()
{
    const auto audio =
        tx_dsp_reference::sine(SAMPLE_RATE, 1000.0, 0.5, 48000);
    const auto output = run_modulator(tx_modulation::nfm, audio);
    const auto frequency =
        tx_dsp_reference::instantaneous_frequency(output, SAMPLE_RATE);
    const double peak_deviation = tx_dsp_reference::peak_absolute(frequency);

    const double occupied_bandwidth =
        occupied_bandwidth_99(output, SAMPLE_RATE);

    TEST_CHECK(std::abs(peak_deviation - 2500.0) <= 25.0);
    TEST_CHECK(occupied_bandwidth <= 20000.0);
    for (const auto &sample : output)
        TEST_CHECK(std::abs(std::abs(sample) - 1.0f) <= 0.001f);

    std::cout << "NFM peak_deviation_hz=" << peak_deviation
              << " occupied_bandwidth_99_hz=" << occupied_bandwidth << "\n";
}

void test_ssb_mode(tx_modulation mode, bool upper)
{
    for (double tone : {300.0, 1000.0, 3000.0})
    {
        const auto audio =
            tx_dsp_reference::sine(SAMPLE_RATE, tone, 0.5, 48000);
        const auto output = settled(run_modulator(mode, audio));

        const double positive =
            tx_dsp_reference::tone_power(output, SAMPLE_RATE, tone);
        const double negative =
            tx_dsp_reference::tone_power(output, SAMPLE_RATE, -tone);
        const double wanted = upper ? positive : negative;
        const double unwanted = upper ? negative : positive;
        const double carrier =
            tx_dsp_reference::tone_power(output, SAMPLE_RATE, 0.0);

        const double sideband_suppression =
            tx_dsp_reference::suppression_db(wanted, unwanted);
        const double carrier_suppression =
            tx_dsp_reference::suppression_db(wanted, carrier);

        TEST_CHECK(sideband_suppression >= 40.0);
        TEST_CHECK(carrier_suppression >= 40.0);

        std::cout << (upper ? "USB" : "LSB")
                  << " tone_hz=" << tone
                  << " sideband_suppression_db=" << sideband_suppression
                  << " carrier_suppression_db=" << carrier_suppression << "\n";
    }
}

} // namespace

int main()
{
    test_parameter_validation();
    test_am();
    test_nfm();
    test_ssb_mode(tx_modulation::usb, true);
    test_ssb_mode(tx_modulation::lsb, false);

    std::cout << "tx GNU Radio modulator tests: PASS\n";
    return 0;
}
