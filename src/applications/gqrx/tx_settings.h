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
#ifndef TX_SETTINGS_H
#define TX_SETTINGS_H

#include <cmath>
#include <string>

class tx_settings
{
public:
    enum class mode { am, usb, lsb, nfm };

    static constexpr double default_audio_rate = 48000.0;
    static constexpr double default_voice_low_hz = 300.0;
    static constexpr double default_voice_high_hz = 3000.0;
    static constexpr double voice_transition_hz = 200.0;
    static constexpr double default_am_depth = 0.5;
    static constexpr double default_nfm_deviation_hz = 5000.0;

    mode modulation = mode::nfm;
    double frequency_hz = 0.0;
    double sample_rate = 0.0;
    double audio_rate = default_audio_rate;
    double voice_low_hz = default_voice_low_hz;
    double voice_high_hz = default_voice_high_hz;
    double mic_gain = 1.0;
    double tx_gain = 0.0;
    double am_depth = default_am_depth;
    double nfm_deviation_hz = default_nfm_deviation_hz;

    bool validate(std::string &reason) const
    {
        if (!positive_finite(frequency_hz))
            return fail(reason, "TX frequency must be finite and positive");
        if (!positive_finite(sample_rate))
            return fail(reason, "TX sample rate must be finite and positive");
        if (sample_rate < default_audio_rate)
            return fail(reason, "TX sample rate must be at least 48 kHz");
        if (!positive_finite(audio_rate))
            return fail(reason, "audio sample rate must be finite and positive");
        if (std::abs(audio_rate - default_audio_rate) > 1.0e-9)
            return fail(reason, "TX audio sample rate must be 48 kHz");
        if (!finite_unit(mic_gain))
            return fail(reason, "microphone gain must be in [0, 1]");
        if (!finite_unit(tx_gain))
            return fail(reason, "TX gain must be in [0, 1]");
        if (!positive_finite(voice_low_hz) || !positive_finite(voice_high_hz) ||
            !(voice_low_hz < voice_high_hz))
            return fail(reason, "voice passband must be finite, positive and ordered");
        if (!(voice_high_hz < audio_rate / 2.0))
            return fail(reason, "voice passband exceeds audio Nyquist frequency");
        if (!(voice_low_hz > voice_transition_hz) ||
            !(voice_high_hz < audio_rate / 2.0 - voice_transition_hz))
            return fail(reason, "voice passband leaves insufficient FIR transition margin");

        const double half_rate = sample_rate / 2.0;
        switch (modulation)
        {
        case mode::am:
            if (!(am_depth > 0.0 && am_depth < 1.0) ||
                !std::isfinite(am_depth))
                return fail(reason, "AM modulation depth must be in (0, 1)");
            if (!(voice_high_hz < half_rate))
                return fail(reason, "TX sample rate is too low for configured voice bandwidth");
            break;

        case mode::usb:
        case mode::lsb:
            if (!(voice_high_hz < half_rate))
                return fail(reason, "TX sample rate is too low for configured voice bandwidth");
            break;

        case mode::nfm:
            if (!positive_finite(nfm_deviation_hz))
                return fail(reason, "NFM deviation must be finite and positive");
            // Carson's rule uses the highest modulating frequency. The
            // finite voice FIR still has transition-band energy above the
            // nominal passband edge, so include that width in the conservative
            // Nyquist guard instead of certifying energy past half-rate.
            if (!(nfm_deviation_hz + voice_high_hz +
                  voice_transition_hz < half_rate))
                return fail(reason, "TX sample rate is too low for configured NFM deviation and audio bandwidth");
            break;

        default:
            return fail(reason, "unsupported TX modulation mode");
        }

        reason.clear();
        return true;
    }

    static bool normalized_gain_to_db(double normalized,
                                      double minimum_db,
                                      double maximum_db,
                                      double &gain_db)
    {
        if (!finite_unit(normalized) || !std::isfinite(minimum_db) ||
            !std::isfinite(maximum_db) || maximum_db < minimum_db)
            return false;
        gain_db = minimum_db + normalized * (maximum_db - minimum_db);
        return std::isfinite(gain_db);
    }

private:
    static bool positive_finite(double value)
    {
        return value > 0.0 && std::isfinite(value);
    }

    static bool finite_unit(double value)
    {
        return value >= 0.0 && value <= 1.0 && std::isfinite(value);
    }

    static bool fail(std::string &reason, const char *message)
    {
        reason = message;
        return false;
    }
};

#endif // TX_SETTINGS_H
