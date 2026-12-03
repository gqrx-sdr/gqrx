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
#include "tx_dsp_reference.h"

#include <algorithm>
#include "test_check.h"
#include <cmath>
#include <complex>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace tx_dsp_reference;

static bool close_to(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

static void test_am_reference()
{
    const double fs = 48000.0;
    const auto audio = sine(fs, 1000.0, 1.0, 4800);
    const auto rf = am_modulate(audio, 0.5);

    TEST_CHECK(close_to(am_modulation_depth(rf), 0.5, 0.001));
    TEST_CHECK(peak_magnitude(rf) <= 1.000001);

    bool rejected = false;
    try { (void)am_modulate(audio, 1.0); }
    catch (const std::invalid_argument &) { rejected = true; }
    TEST_CHECK(rejected);
}

static void test_ssb_reference()
{
    const double fs = 48000.0;
    const double tone = 1000.0;
    const std::size_t count = 4800;

    const auto usb = ideal_ssb_tone(fs, tone, 0.8, count, true);
    const double usb_wanted = tone_power(usb, fs, tone);
    const double usb_image = tone_power(usb, fs, -tone);
    const double usb_carrier = tone_power(usb, fs, 0.0);
    TEST_CHECK(suppression_db(usb_wanted, usb_image) > 120.0);
    TEST_CHECK(suppression_db(usb_wanted, usb_carrier) > 120.0);
    TEST_CHECK(peak_magnitude(usb) <= 0.800001);

    const auto lsb = ideal_ssb_tone(fs, tone, 0.8, count, false);
    const double lsb_wanted = tone_power(lsb, fs, -tone);
    const double lsb_image = tone_power(lsb, fs, tone);
    const double lsb_carrier = tone_power(lsb, fs, 0.0);
    TEST_CHECK(suppression_db(lsb_wanted, lsb_image) > 120.0);
    TEST_CHECK(suppression_db(lsb_wanted, lsb_carrier) > 120.0);
    TEST_CHECK(peak_magnitude(lsb) <= 0.800001);
}

static void test_nfm_reference()
{
    const double fs = 48000.0;
    const double max_deviation = 5000.0;
    const auto audio = sine(fs, 1000.0, 0.5, 4800);
    const auto rf = fm_modulate(audio, fs, max_deviation);
    const auto frequency = instantaneous_frequency(rf, fs);

    // A 0.5 full-scale tone should command half of the configured deviation.
    TEST_CHECK(close_to(peak_absolute(frequency), 2500.0, 2.0));
    TEST_CHECK(close_to(peak_magnitude(rf), 1.0, 1e-5));
}

static void test_invalid_samples()
{
    std::vector<float> bad = {0.0f, 1.1f};
    bool am_rejected = false;
    bool fm_rejected = false;
    try { (void)am_modulate(bad, 0.5); }
    catch (const std::invalid_argument &) { am_rejected = true; }
    try { (void)fm_modulate(bad, 48000.0, 5000.0); }
    catch (const std::invalid_argument &) { fm_rejected = true; }
    TEST_CHECK(am_rejected && fm_rejected);
}

int main()
{
    test_am_reference();
    test_ssb_reference();
    test_nfm_reference();
    test_invalid_samples();
    std::cout << "tx dsp reference tests: PASS\n";
    return 0;
}
