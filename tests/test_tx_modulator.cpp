/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Md. Fazlul Karim.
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
#include <algorithm>
#include <cmath>
#include <complex>
#include <set>
#include <vector>

#include <gnuradio/blocks/vector_sink.h>
#include <gnuradio/blocks/vector_source.h>
#include <gnuradio/top_block.h>

#include "dsp/tx_modulator.h"
#include "test_util.h"

namespace {

const double kPi = 3.14159265358979323846;
const double kAudioRate = 48000.0;
const double kQuadRate = 96000.0;

std::vector<float> make_tone(double freq, double amplitude, double seconds)
{
    const size_t n = static_cast<size_t>(seconds * kAudioRate);
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i)
        v[i] = static_cast<float>(amplitude * std::sin(2.0 * kPi * freq * static_cast<double>(i) / kAudioRate));
    return v;
}

std::vector<gr_complex> run_modulator(const tx_modulator_sptr &mod, const std::vector<float> &audio)
{
    gr::top_block_sptr tb = gr::make_top_block("test_tx_modulator");
    gr::blocks::vector_source_f::sptr src = gr::blocks::vector_source_f::make(audio, false);
    gr::blocks::vector_sink_c::sptr snk = gr::blocks::vector_sink_c::make();

    tb->connect(src, 0, mod, 0);
    tb->connect(mod, 0, snk, 0);
    tb->run();

    return snk->data();
}

/** Magnitude of the DFT of x[start:] at frequency f, normalised by length. */
double bin_magnitude(const std::vector<gr_complex> &x, size_t start, double f)
{
    std::complex<double> acc(0.0, 0.0);
    const double w = -2.0 * kPi * f / kQuadRate;
    for (size_t n = start; n < x.size(); ++n)
        acc += std::complex<double>(x[n]) * std::polar(1.0, w * static_cast<double>(n - start));
    return std::abs(acc) / static_cast<double>(x.size() - start);
}

/** Instantaneous frequency in Hz from consecutive sample phase differences. */
std::vector<double> inst_freq(const std::vector<gr_complex> &x, size_t start)
{
    std::vector<double> f;
    for (size_t n = start + 1; n < x.size(); ++n)
    {
        std::complex<double> d = std::complex<double>(x[n]) * std::conj(std::complex<double>(x[n - 1]));
        f.push_back(std::arg(d) * kQuadRate / (2.0 * kPi));
    }
    return f;
}

double max_abs(const std::vector<double> &v)
{
    double m = 0.0;
    for (double d : v)
        m = std::max(m, std::fabs(d));
    return m;
}

double db(double ratio)
{
    return 20.0 * std::log10(ratio);
}

/** Magnitude of a real series' DFT at frequency f (sampled at the quad rate). */
double series_bin(const std::vector<double> &x, double f)
{
    std::complex<double> acc(0.0, 0.0);
    const double w = -2.0 * kPi * f / kQuadRate;
    for (size_t n = 0; n < x.size(); ++n)
        acc += x[n] * std::polar(1.0, w * static_cast<double>(n));
    return std::abs(acc) / static_cast<double>(x.size());
}

} // namespace

static void test_nfm_deviation_is_bounded()
{
    const double max_dev = 5000.0;
    tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
    mod->set_mode(TX_MOD_NFM);
    mod->set_fm_max_dev(static_cast<float>(max_dev));
    mod->set_rf_drive(0.8f);
    mod->set_mic_gain_db(20.0f);   // deliberately overdrive the input

    std::vector<gr_complex> out = run_modulator(mod, make_tone(1000.0, 0.8, 1.0));
    CHECK(out.size() > 40000);

    const size_t start = out.size() / 3;
    std::vector<double> f = inst_freq(out, start);
    double peak = max_abs(f);

    CHECK_VAL(peak > 0.5 * max_dev, "peak deviation %.0f Hz", peak);
    CHECK_VAL(peak < 1.5 * max_dev, "peak deviation %.0f Hz", peak);

    double max_env = 0.0;
    double sum_env = 0.0;
    for (size_t n = start; n < out.size(); ++n)
    {
        double m = std::abs(out[n]);
        max_env = std::max(max_env, m);
        sum_env += m;
    }
    double mean_env = sum_env / static_cast<double>(out.size() - start);
    CHECK_VAL(max_env <= 1.0001, "max envelope %.4f", max_env);
    CHECK_VAL(mean_env > 0.4, "mean envelope %.3f", mean_env);

    // The ALC must be working hard with +20 dB of overdrive.
    CHECK_VAL(mod->get_alc_reduction_db() > 6.0f, "ALC %.1f dB", static_cast<double>(mod->get_alc_reduction_db()));
}

static void test_nfm_rejects_out_of_band_audio()
{
    const double max_dev = 5000.0;
    tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
    mod->set_mode(TX_MOD_NFM);
    mod->set_fm_max_dev(static_cast<float>(max_dev));
    mod->set_rf_drive(0.8f);

    // 15 kHz is far outside the 300-3000 Hz voice passband.
    std::vector<gr_complex> out = run_modulator(mod, make_tone(15000.0, 0.9, 1.0));
    std::vector<double> f = inst_freq(out, out.size() / 3);
    double peak = max_abs(f);
    CHECK_VAL(peak < 0.1 * max_dev, "out-of-band deviation %.0f Hz", peak);
}

static void test_ctcss_subtone()
{
    tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
    mod->set_mode(TX_MOD_NFM);
    mod->set_fm_max_dev(5000.0f);
    mod->set_rf_drive(0.8f);
    mod->set_input_source(TX_INPUT_SILENCE);
    mod->set_ctcss_freq(100.0f);
    mod->set_tone_mode(TX_TONE_CTCSS);

    std::vector<float> silence(static_cast<size_t>(kAudioRate), 0.0f);
    std::vector<gr_complex> out = run_modulator(mod, silence);
    std::vector<double> f = inst_freq(out, out.size() / 3);

    // The sub-tone is 15% of the maximum deviation (750 Hz peak). A DFT of a
    // real sine of that amplitude has magnitude 375 Hz.
    double at_100 = series_bin(f, 100.0);
    double at_150 = series_bin(f, 150.0);
    CHECK_VAL(at_100 > 250.0 && at_100 < 550.0, "CTCSS deviation %.0f Hz", at_100);
    CHECK(at_100 > 10.0 * at_150);
}

static void test_dcs_golay_words()
{
    // D023N: 9 data bits 000010011, framing bits 100, parity 11101100011.
    uint32_t d023 = tx_modulator::build_dcs_golay_word(23, false);
    CHECK((d023 & 0xFFFu) == 0x813u);
    CHECK((d023 >> 12) == 0x763u);

    // The inverted code is the bitwise complement of the 23-bit word.
    CHECK(tx_modulator::build_dcs_golay_word(23, true) == ((~d023) & 0x7FFFFFu));

    // Every codeword has to be divisible by the Golay generator polynomial.
    const uint32_t poly = 0xC75u;
    std::set<uint32_t> seen;
    for (int i = 0; i < tx_modulator::NUM_DCS_CODES; ++i)
    {
        for (int inv = 0; inv < 2; ++inv)
        {
            uint32_t word = tx_modulator::build_dcs_golay_word(tx_modulator::DCS_CODES_OCTAL[i], inv != 0);
            uint32_t rem = word;
            for (int bit = 22; bit >= 11; --bit)
            {
                if ((rem >> bit) & 1u)
                    rem ^= poly << (bit - 11);
            }
            CHECK(rem == 0u);
            if (!inv)
                seen.insert(word);
        }
    }
    CHECK(seen.size() == static_cast<size_t>(tx_modulator::NUM_DCS_CODES));
}

static void test_ctcss_table()
{
    CHECK(tx_modulator::NUM_CTCSS_TONES == 38);
    for (int i = 1; i < tx_modulator::NUM_CTCSS_TONES; ++i)
        CHECK(tx_modulator::CTCSS_TONES_HZ[i] > tx_modulator::CTCSS_TONES_HZ[i - 1]);
    CHECK(tx_modulator::CTCSS_TONES_HZ[0] == 67.0f);
    CHECK(tx_modulator::CTCSS_TONES_HZ[tx_modulator::NUM_CTCSS_TONES - 1] == 250.3f);
}

static void test_am_envelope()
{
    tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
    mod->set_mode(TX_MOD_AM);
    mod->set_rf_drive(0.8f);

    std::vector<gr_complex> out = run_modulator(mod, make_tone(1000.0, 0.5, 1.0));
    const size_t start = out.size() / 3;

    double carrier = bin_magnitude(out, start, 0.0);
    double usb = bin_magnitude(out, start, 1000.0);
    double lsb = bin_magnitude(out, start, -1000.0);

    CHECK_VAL(carrier > 0.2 && carrier < 0.6, "carrier %.3f", carrier);
    CHECK_VAL(usb > 0.03, "upper sideband %.3f", usb);
    CHECK_VAL(std::fabs(db(usb / lsb)) < 3.0, "sideband imbalance %.1f dB", db(usb / lsb));

    double max_env = 0.0;
    for (size_t n = start; n < out.size(); ++n)
        max_env = std::max(max_env, static_cast<double>(std::abs(out[n])));
    CHECK_VAL(max_env <= 1.0001, "max envelope %.4f", max_env);
}

static void test_ssb_sideband_suppression()
{
    for (int upper = 0; upper < 2; ++upper)
    {
        tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
        mod->set_mode(upper ? TX_MOD_USB : TX_MOD_LSB);
        mod->set_rf_drive(0.8f);

        std::vector<gr_complex> out = run_modulator(mod, make_tone(1000.0, 0.5, 1.0));
        const size_t start = out.size() / 3;

        double wanted = bin_magnitude(out, start, upper ? 1000.0 : -1000.0);
        double unwanted = bin_magnitude(out, start, upper ? -1000.0 : 1000.0);
        double carrier = bin_magnitude(out, start, 0.0);

        CHECK_VAL(wanted > 0.2, "wanted sideband %.3f", wanted);
        CHECK_VAL(db(wanted / unwanted) > 35.0, "opposite sideband only %.1f dB down", db(wanted / unwanted));
        CHECK_VAL(db(wanted / carrier) > 35.0, "carrier only %.1f dB down", db(wanted / carrier));
    }
}

static void test_cw_keying_is_click_free()
{
    tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
    mod->set_mode(TX_MOD_CWU);
    mod->set_cw_offset(700.0);
    mod->set_cw_wpm(20);
    mod->set_rf_drive(0.8f);
    mod->queue_cw_text("T");     // one dah: 3 dit units = 0.18 s at 20 wpm

    std::vector<float> silence(static_cast<size_t>(0.6 * kAudioRate), 0.0f);
    std::vector<gr_complex> out = run_modulator(mod, silence);
    CHECK(out.size() > 40000);

    std::vector<double> env(out.size());
    for (size_t n = 0; n < out.size(); ++n)
        env[n] = std::abs(out[n]);

    double peak = *std::max_element(env.begin(), env.end());
    CHECK_VAL(peak > 0.4, "peak %.3f", peak);
    CHECK_VAL(peak <= 1.0001, "peak %.4f", peak);

    // A hard-keyed carrier jumps by ~0.8 in one sample; the raised-cosine
    // shaping has to keep every step tiny.
    double max_step = 0.0;
    for (size_t n = 1; n < env.size(); ++n)
        max_step = std::max(max_step, std::fabs(env[n] - env[n - 1]));
    CHECK_VAL(max_step < 0.02, "max envelope step %.4f", max_step);

    size_t key_down = 0;
    for (double e : env)
    {
        if (e > 0.4)
            ++key_down;
    }
    CHECK_VAL(key_down > 14000 && key_down < 20000, "key down for %zu samples", key_down);

    // Key is up again at the end of the message.
    double tail = 0.0;
    for (size_t n = out.size() - 4000; n < out.size(); ++n)
        tail = std::max(tail, env[n]);
    CHECK_VAL(tail < 0.05, "tail envelope %.4f", tail);
}

static void test_silence_flush_produces_zeros()
{
    tx_modulator_sptr mod = make_tx_modulator(static_cast<float>(kAudioRate), static_cast<float>(kQuadRate));
    mod->set_mode(TX_MOD_NFM);
    mod->set_rf_drive(0.8f);
    mod->set_silence_flush(true);

    std::vector<gr_complex> out = run_modulator(mod, make_tone(1000.0, 0.8, 0.5));
    double peak = 0.0;
    for (const gr_complex &z : out)
        peak = std::max(peak, static_cast<double>(std::abs(z)));
    CHECK_VAL(peak < 1.0e-3, "peak %.6f", peak);
}

int main()
{
    test_dcs_golay_words();
    test_ctcss_table();
    test_nfm_deviation_is_bounded();
    test_nfm_rejects_out_of_band_audio();
    test_ctcss_subtone();
    test_am_envelope();
    test_ssb_sideband_suppression();
    test_cw_keying_is_click_free();
    test_silence_flush_produces_zeros();
    return test_result();
}
