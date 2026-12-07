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
#include <gnuradio/blocks/head.h>
#include <gnuradio/blocks/vector_sink.h>
#include <gnuradio/blocks/vector_source.h>
#include <gnuradio/top_block.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>
#include <vector>

#include "applications/gqrx/tx_device_support.h"
#include "dsp/tx_modulator.h"

static const double AUDIO_RATE = 48000.0;
static const double RF_RATE = 2400000.0;
static const double DEVIATION = 5000.0;

static int failures = 0;

static void check(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::printf("FAIL: %s\n", what.c_str());
        failures++;
    }
    else
    {
        std::printf("ok:   %s\n", what.c_str());
    }
}

static std::vector<float> make_tone(double freq_hz, double amplitude, double seconds)
{
    std::vector<float> samples((size_t)(seconds * AUDIO_RATE));
    for (size_t i = 0; i < samples.size(); i++)
        samples[i] = (float)(amplitude * std::sin(2.0 * M_PI * freq_hz * i / AUDIO_RATE));
    return samples;
}

static std::vector<gr_complex> run_at_rate(tx_modulator::mode mode,
                                          const std::vector<float> &input,
                                          double rf_rate)
{
    auto source = gr::blocks::vector_source_f::make(input, false);
    auto modulator = make_tx_modulator(mode, AUDIO_RATE, rf_rate, DEVIATION);
    auto sink = gr::blocks::vector_sink_c::make();

    gr::top_block_sptr tb = gr::make_top_block("tx modulator test");
    tb->connect(source, 0, modulator, 0);
    tb->connect(modulator, 0, sink, 0);
    tb->run();

    return sink->data();
}

static std::vector<gr_complex> run(tx_modulator::mode mode,
                                   const std::vector<float> &input)
{
    return run_at_rate(mode, input, RF_RATE);
}

static double mean_phase_increment(const std::vector<gr_complex> &samples,
                                   size_t start,
                                   size_t count)
{
    double sum = 0.0;
    for (size_t i = start + 1; i < start + count && i < samples.size(); i++)
        sum += (double)std::arg(samples[i] * std::conj(samples[i - 1]));

    return sum / (double)(count - 1);
}

static void test_am()
{
    const std::vector<gr_complex> out = run(tx_modulator::MODE_AM,
                                            make_tone(1000.0, 0.8, 0.25));

    check(!out.empty(), "AM produces output");

    const size_t start = (size_t)(0.08 * RF_RATE);
    const size_t count = (size_t)(0.1 * RF_RATE);
    float min_mag = 1e9f;
    float max_mag = 0.0f;
    double sum_mag = 0.0;

    for (size_t i = start; i < start + count && i < out.size(); i++)
    {
        float mag = std::abs(out[i]);
        min_mag = std::min(min_mag, mag);
        max_mag = std::max(max_mag, mag);
        sum_mag += (double)mag;
    }

    double mean_mag = sum_mag / (double)count;

    std::printf("AM envelope: min=%.3f max=%.3f mean=%.3f\n",
                (double)min_mag, (double)max_mag, mean_mag);

    check(min_mag > 0.05f && min_mag < 0.2f, "AM minimum envelope");
    check(max_mag > 0.8f && max_mag < 0.95f, "AM maximum envelope");
    check(mean_mag > 0.45 && mean_mag < 0.55, "AM average envelope");
}

static void test_nfm()
{
    const std::vector<gr_complex> out = run(tx_modulator::MODE_NFM,
                                            make_tone(1000.0, 1.0, 0.25));

    check(!out.empty(), "NFM produces output");

    const size_t start = (size_t)(0.08 * RF_RATE);
    const size_t count = (size_t)(0.1 * RF_RATE);
    double max_dev = 0.0;
    double sum_mag = 0.0;

    for (size_t i = start + 1; i < start + count && i < out.size(); i++)
    {
        double inc = (double)std::arg(out[i] * std::conj(out[i - 1]));
        max_dev = std::max(max_dev, std::abs(inc));
        sum_mag += (double)std::abs(out[i]);
    }

    double expected_max = 2.0 * M_PI * DEVIATION / RF_RATE;
    double mean_mag = sum_mag / (double)count;

    std::printf("NFM: max phase inc=%.5f (expected ~%.5f), mean mag=%.3f\n",
                max_dev, expected_max, mean_mag);

    check(max_dev > 0.010 && max_dev < 0.017, "NFM deviation is bounded");
    check(mean_mag > 0.8 && mean_mag < 1.2, "NFM constant envelope");
}

static void test_ssb()
{
    const size_t start = (size_t)(0.08 * RF_RATE);
    const size_t count = (size_t)(0.1 * RF_RATE);
    const double expected = 2.0 * M_PI * 1000.0 / RF_RATE;

    const std::vector<gr_complex> usb = run(tx_modulator::MODE_USB,
                                            make_tone(1000.0, 0.8, 0.25));
    const std::vector<gr_complex> lsb = run(tx_modulator::MODE_LSB,
                                            make_tone(1000.0, 0.8, 0.25));

    check(!usb.empty(), "USB produces output");
    check(!lsb.empty(), "LSB produces output");

    double usb_inc = mean_phase_increment(usb, start, count);
    double lsb_inc = mean_phase_increment(lsb, start, count);
    double usb_mag = (double)std::abs(usb[start + count / 2]);

    std::printf("SSB: usb=%.5f lsb=%.5f (expected +/-%.5f), mag=%.3f\n",
                usb_inc, lsb_inc, expected, usb_mag);

    check(usb_inc > expected * 0.95 && usb_inc < expected * 1.05, "USB sideband");
    check(lsb_inc < -expected * 0.95 && lsb_inc > -expected * 1.05, "LSB sideband");
    check(usb_mag > 0.7 && usb_mag < 0.9, "SSB amplitude");
}

static void test_cw()
{
    // Carrier is infinite, so cap output with head.
    auto source = gr::blocks::vector_source_f::make(make_tone(1000.0, 0.8, 0.25), false);
    auto modulator = make_tx_modulator(tx_modulator::MODE_CW, AUDIO_RATE, RF_RATE, DEVIATION);
    auto head = gr::blocks::head::make(sizeof(gr_complex), (size_t)(0.1 * RF_RATE));
    auto sink = gr::blocks::vector_sink_c::make();
    gr::top_block_sptr tb = gr::make_top_block("cw test");
    tb->connect(source, 0, modulator, 0);
    tb->connect(modulator, 0, head, 0);
    tb->connect(head, 0, sink, 0);
    tb->run();
    const std::vector<gr_complex> out = sink->data();
    check(!out.empty(), "CW produces output");
    double sum = 0.0;
    for (size_t i = 1000; i < 3000 && i < out.size(); i++)
        sum += (double)std::abs(out[i]);
    double mean = sum / 2000.0;
    std::printf("CW: mean=%.3f\n", mean);
    check(mean > 0.45 && mean < 0.55, "CW carrier level");
}

static void test_ctcss()
{
    auto tone = make_tone(1000.0, 0.8, 0.25);
    auto plain = run(tx_modulator::MODE_NFM, tone);
    auto source = gr::blocks::vector_source_f::make(tone, false);
    auto mod = make_tx_modulator(tx_modulator::MODE_NFM, AUDIO_RATE, RF_RATE, DEVIATION, 88.5);
    auto sink = gr::blocks::vector_sink_c::make();
    gr::top_block_sptr tb = gr::make_top_block("ctcss");
    tb->connect(source, 0, mod, 0);
    tb->connect(mod, 0, sink, 0);
    tb->run();
    const std::vector<gr_complex> with = sink->data();
    check(!with.empty() && !plain.empty(), "CTCSS produces output");
    size_t n = std::min(with.size(), plain.size());
    double diff = 0.0;
    for (size_t i = 1000; i < 5000 && i < n; i++)
        diff += std::norm(with[i] - plain[i]);
    diff /= 4000.0;
    std::printf("CTCSS diff=%.6f\n", diff);
    check(diff > 1e-6, "CTCSS tone changes output");
}

static void test_hardware_rates()
{
    const double rates[] = {2304000.0, 2500000.0, 2380952.38};

    for (double rate : rates)
    {
        const std::string label = std::to_string((long long)rate);

        const std::vector<gr_complex> am = run_at_rate(tx_modulator::MODE_AM,
                                                       make_tone(1000.0, 0.8, 0.25),
                                                       rate);
        check(!am.empty(), "AM produces output at " + label + " Hz");

        const size_t start = (size_t)(0.08 * rate);
        const size_t count = (size_t)(0.1 * rate);
        double sum_mag = 0.0;

        for (size_t i = start; i < start + count && i < am.size(); i++)
            sum_mag += (double)std::abs(am[i]);

        double mean_mag = sum_mag / (double)count;
        std::printf("AM at %.0f Hz: mean=%.3f\n", rate, mean_mag);
        check(mean_mag > 0.45 && mean_mag < 0.55,
              "AM carrier level at " + label + " Hz");

        const std::vector<gr_complex> nfm = run_at_rate(tx_modulator::MODE_NFM,
                                                        make_tone(1000.0, 1.0, 0.25),
                                                        rate);
        check(!nfm.empty(), "NFM produces output at " + label + " Hz");

        double max_dev = 0.0;
        for (size_t i = start + 1; i < start + count && i < nfm.size(); i++)
        {
            double inc = (double)std::arg(nfm[i] * std::conj(nfm[i - 1]));
            max_dev = std::max(max_dev, std::abs(inc));
        }

        const double expected = 2.0 * M_PI * DEVIATION / rate;
        std::printf("NFM at %.0f Hz: max phase inc=%.5f (expected ~%.5f)\n",
                    rate, max_dev, expected);
        check(max_dev > expected * 0.8 && max_dev < expected * 1.2,
              "NFM deviation at " + label + " Hz");
    }
}

static void test_device_support()
{
    check(tx_device_support::supports_tx("hackrf=0"), "HackRF supports TX");
    check(tx_device_support::supports_tx("uhd,args=type=b200"), "USRP supports TX");
    check(tx_device_support::supports_tx("plutosdr"), "PlutoSDR supports TX");
    check(tx_device_support::supports_tx("lime=0"), "LimeSDR supports TX");
    check(tx_device_support::supports_tx("bladerf=0"), "bladeRF supports TX");
    check(tx_device_support::supports_tx("soapy=driver=plutosdr"), "Soapy Pluto supports TX");
    check(tx_device_support::supports_tx("soapy=driver=limesdr"), "Soapy Lime supports TX");
    check(!tx_device_support::supports_tx("soapy=driver=rtlsdr"), "Soapy RTL-SDR does not support TX");
    check(!tx_device_support::supports_tx("rtl=0"), "RTL-SDR does not support TX");
    check(!tx_device_support::supports_tx("airspy=0"), "Airspy does not support TX");
    check(!tx_device_support::supports_tx("file=/tmp/iq"), "File source does not support TX");
    check(!tx_device_support::supports_tx(""), "Empty device does not support TX");
    check(tx_device_support::driver_name("hackrf=0") == "hackrf", "Driver name parsing");
}

static void test_ctcss();
int main()
{
    test_am();
    test_nfm();
    test_ssb();
    test_cw();
    test_ctcss();
    test_hardware_rates();
    test_device_support();

    if (failures > 0)
    {
        std::printf("\n%d check(s) failed\n", failures);
        return 1;
    }

    std::printf("\nAll TX modulator checks passed\n");
    return 0;
}
