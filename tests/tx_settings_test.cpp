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
#include "tx_settings.h"

#include "test_check.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

static tx_settings valid_settings(tx_settings::mode mode)
{
    tx_settings settings;
    settings.modulation = mode;
    settings.frequency_hz = 144500000.0;
    settings.sample_rate = 192000.0;
    return settings;
}

static void test_defaults_and_modes()
{
    std::string reason;
    for (auto mode : {tx_settings::mode::am, tx_settings::mode::usb,
                      tx_settings::mode::lsb, tx_settings::mode::nfm})
    {
        auto settings = valid_settings(mode);
        TEST_CHECK(settings.validate(reason));
        TEST_CHECK(reason.empty());
    }
}

static void test_normalized_controls()
{
    std::string reason;
    for (double value : {0.0, 0.5, 1.0})
    {
        auto settings = valid_settings(tx_settings::mode::nfm);
        settings.mic_gain = value;
        settings.tx_gain = value;
        TEST_CHECK(settings.validate(reason));
    }

    for (double invalid : {-0.01, 1.01,
                           std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()})
    {
        auto settings = valid_settings(tx_settings::mode::am);
        settings.mic_gain = invalid;
        TEST_CHECK(!settings.validate(reason));
        settings = valid_settings(tx_settings::mode::am);
        settings.tx_gain = invalid;
        TEST_CHECK(!settings.validate(reason));
    }
}

static void test_sample_rate_guards()
{
    std::string reason;

    // The production baseband modulation domain is fixed at 48 kHz. Reject
    // lower device rates during side-effect-free settings validation rather
    // than discovering the incompatibility after TX hardware is opened.
    for (auto mode : {tx_settings::mode::am, tx_settings::mode::usb,
                      tx_settings::mode::lsb, tx_settings::mode::nfm})
    {
        auto settings = valid_settings(mode);
        settings.sample_rate = 47999.0;
        TEST_CHECK(!settings.validate(reason));
        TEST_CHECK(reason == "TX sample rate must be at least 48 kHz");

        settings.sample_rate = 48000.0;
        TEST_CHECK(settings.validate(reason));
    }

    // NFM still applies its own Carson-rule bandwidth guard at the minimum
    // supported device rate.
    auto nfm = valid_settings(tx_settings::mode::nfm);
    nfm.sample_rate = 48000.0;
    nfm.voice_high_hz = 3000.0;
    nfm.nfm_deviation_hz = 20800.0;
    TEST_CHECK(!nfm.validate(reason));
    nfm.nfm_deviation_hz = 20799.0;
    TEST_CHECK(nfm.validate(reason));
}

static void test_invalid_common_values()
{
    std::string reason;

    auto settings = valid_settings(tx_settings::mode::usb);
    settings.frequency_hz = 0.0;
    TEST_CHECK(!settings.validate(reason));

    settings = valid_settings(tx_settings::mode::usb);
    settings.audio_rate = 44100.0;
    TEST_CHECK(!settings.validate(reason));
    TEST_CHECK(reason == "TX audio sample rate must be 48 kHz");

    settings.audio_rate = tx_settings::default_audio_rate;
    TEST_CHECK(settings.validate(reason));

    settings = valid_settings(tx_settings::mode::usb);
    settings.voice_low_hz = 3500.0;
    settings.voice_high_hz = 3000.0;
    TEST_CHECK(!settings.validate(reason));

    settings = valid_settings(tx_settings::mode::usb);
    settings.voice_low_hz = tx_settings::voice_transition_hz;
    TEST_CHECK(!settings.validate(reason));
    TEST_CHECK(reason.find("transition margin") != std::string::npos);

    settings = valid_settings(tx_settings::mode::usb);
    settings.modulation = static_cast<tx_settings::mode>(99);
    TEST_CHECK(!settings.validate(reason));
    TEST_CHECK(reason == "unsupported TX modulation mode");
}

static void test_mode_specific_validation()
{
    std::string reason;
    const double nan = std::numeric_limits<double>::quiet_NaN();

    auto am = valid_settings(tx_settings::mode::am);
    am.am_depth = 1.0;
    TEST_CHECK(!am.validate(reason));
    am = valid_settings(tx_settings::mode::am);
    am.nfm_deviation_hz = nan;
    TEST_CHECK(am.validate(reason));

    auto usb = valid_settings(tx_settings::mode::usb);
    usb.am_depth = nan;
    usb.nfm_deviation_hz = nan;
    TEST_CHECK(usb.validate(reason));

    auto lsb = valid_settings(tx_settings::mode::lsb);
    lsb.am_depth = 2.0;
    lsb.nfm_deviation_hz = -1.0;
    TEST_CHECK(lsb.validate(reason));

    auto nfm = valid_settings(tx_settings::mode::nfm);
    nfm.nfm_deviation_hz = nan;
    TEST_CHECK(!nfm.validate(reason));

    nfm = valid_settings(tx_settings::mode::nfm);
    nfm.am_depth = nan;
    TEST_CHECK(nfm.validate(reason));
}

static void test_gain_mapping()
{
    double gain = 0.0;
    TEST_CHECK(tx_settings::normalized_gain_to_db(0.0, -20.0, 47.0, gain));
    TEST_CHECK(std::abs(gain - (-20.0)) < 1e-12);
    TEST_CHECK(tx_settings::normalized_gain_to_db(0.5, -20.0, 47.0, gain));
    TEST_CHECK(std::abs(gain - 13.5) < 1e-12);
    TEST_CHECK(tx_settings::normalized_gain_to_db(1.0, -20.0, 47.0, gain));
    TEST_CHECK(std::abs(gain - 47.0) < 1e-12);

    TEST_CHECK(!tx_settings::normalized_gain_to_db(-0.1, -20.0, 47.0, gain));
    TEST_CHECK(!tx_settings::normalized_gain_to_db(0.5, 10.0, -10.0, gain));
}

int main()
{
    test_defaults_and_modes();
    test_normalized_controls();
    test_sample_rate_guards();
    test_invalid_common_values();
    test_mode_specific_validation();
    test_gain_mapping();
    std::cout << "tx settings tests: PASS\n";
    return 0;
}
