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
#ifndef TX_DSP_REFERENCE_H
#define TX_DSP_REFERENCE_H

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace tx_dsp_reference
{

static constexpr double pi = 3.141592653589793238462643383279502884;

inline std::vector<float> sine(double sample_rate,
                               double frequency,
                               double amplitude,
                               std::size_t count)
{
    if (!(sample_rate > 0.0) || !(frequency >= 0.0) ||
        !std::isfinite(sample_rate) || !std::isfinite(frequency) ||
        !std::isfinite(amplitude))
        throw std::invalid_argument("invalid sine parameters");

    std::vector<float> output(count);
    for (std::size_t i = 0; i < count; ++i)
        output[i] = static_cast<float>(amplitude *
            std::sin(2.0 * pi * frequency * static_cast<double>(i) / sample_rate));
    return output;
}

inline std::vector<std::complex<float>> am_modulate(
    const std::vector<float> &audio,
    double modulation_index)
{
    if (!(modulation_index > 0.0 && modulation_index < 1.0) ||
        !std::isfinite(modulation_index))
        throw std::invalid_argument("AM modulation index must be in (0, 1)");

    const double scale = 1.0 / (1.0 + modulation_index);
    std::vector<std::complex<float>> output;
    output.reserve(audio.size());
    for (float sample : audio)
    {
        if (!std::isfinite(sample) || sample < -1.0f || sample > 1.0f)
            throw std::invalid_argument("AM audio sample outside [-1, 1]");
        const double envelope = (1.0 + modulation_index * sample) * scale;
        output.emplace_back(static_cast<float>(envelope), 0.0f);
    }
    return output;
}

inline std::vector<std::complex<float>> fm_modulate(
    const std::vector<float> &audio,
    double sample_rate,
    double max_deviation)
{
    if (!(sample_rate > 0.0) || !(max_deviation > 0.0) ||
        !std::isfinite(sample_rate) || !std::isfinite(max_deviation))
        throw std::invalid_argument("invalid FM parameters");

    const double sensitivity = 2.0 * pi * max_deviation / sample_rate;
    double phase = 0.0;
    std::vector<std::complex<float>> output;
    output.reserve(audio.size());
    for (float sample : audio)
    {
        if (!std::isfinite(sample) || sample < -1.0f || sample > 1.0f)
            throw std::invalid_argument("FM audio sample outside [-1, 1]");
        phase = std::remainder(phase + sensitivity * sample, 2.0 * pi);
        output.emplace_back(static_cast<float>(std::cos(phase)),
                            static_cast<float>(std::sin(phase)));
    }
    return output;
}

inline std::vector<std::complex<float>> ideal_ssb_tone(
    double sample_rate,
    double tone_frequency,
    double amplitude,
    std::size_t count,
    bool upper_sideband)
{
    if (!(sample_rate > 0.0) || !(tone_frequency > 0.0) ||
        tone_frequency >= sample_rate / 2.0 || !std::isfinite(amplitude))
        throw std::invalid_argument("invalid SSB tone parameters");

    std::vector<std::complex<float>> output(count);
    const double sign = upper_sideband ? 1.0 : -1.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const double phase = 2.0 * pi * tone_frequency * static_cast<double>(i) / sample_rate;
        output[i] = static_cast<float>(amplitude) * std::complex<float>(
            static_cast<float>(std::cos(phase)),
            static_cast<float>(sign * std::sin(phase)));
    }
    return output;
}

inline double peak_magnitude(const std::vector<std::complex<float>> &samples)
{
    double peak = 0.0;
    for (const auto &sample : samples)
        peak = std::max(peak, static_cast<double>(std::abs(sample)));
    return peak;
}

inline double am_modulation_depth(const std::vector<std::complex<float>> &samples)
{
    if (samples.empty())
        throw std::invalid_argument("empty AM sample set");
    double minimum = std::numeric_limits<double>::infinity();
    double maximum = 0.0;
    for (const auto &sample : samples)
    {
        const double envelope = std::abs(sample);
        minimum = std::min(minimum, envelope);
        maximum = std::max(maximum, envelope);
    }
    const double denominator = maximum + minimum;
    if (!(denominator > 0.0))
        throw std::runtime_error("invalid AM envelope");
    return (maximum - minimum) / denominator;
}

inline double tone_power(const std::vector<std::complex<float>> &samples,
                         double sample_rate,
                         double frequency)
{
    if (samples.empty() || !(sample_rate > 0.0) || !std::isfinite(frequency))
        throw std::invalid_argument("invalid tone power parameters");

    std::complex<double> accumulator(0.0, 0.0);
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const double phase = -2.0 * pi * frequency * static_cast<double>(i) / sample_rate;
        const std::complex<double> oscillator(std::cos(phase), std::sin(phase));
        accumulator += static_cast<std::complex<double>>(samples[i]) * oscillator;
    }
    const double normalized = std::abs(accumulator) / static_cast<double>(samples.size());
    return normalized * normalized;
}

inline double suppression_db(double wanted_power, double unwanted_power)
{
    if (!(wanted_power > 0.0) || unwanted_power < 0.0)
        throw std::invalid_argument("invalid suppression powers");
    const double floor = std::numeric_limits<double>::min();
    return 10.0 * std::log10(wanted_power / std::max(unwanted_power, floor));
}

inline std::vector<double> instantaneous_frequency(
    const std::vector<std::complex<float>> &samples,
    double sample_rate)
{
    if (samples.size() < 2 || !(sample_rate > 0.0))
        throw std::invalid_argument("not enough samples for frequency estimate");

    std::vector<double> output(samples.size() - 1);
    for (std::size_t i = 1; i < samples.size(); ++i)
    {
        const std::complex<double> product =
            static_cast<std::complex<double>>(samples[i]) *
            std::conj(static_cast<std::complex<double>>(samples[i - 1]));
        output[i - 1] = std::arg(product) * sample_rate / (2.0 * pi);
    }
    return output;
}

inline double peak_absolute(const std::vector<double> &values)
{
    double peak = 0.0;
    for (double value : values)
        peak = std::max(peak, std::abs(value));
    return peak;
}

} // namespace tx_dsp_reference

#endif // TX_DSP_REFERENCE_H
