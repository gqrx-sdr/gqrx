/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "dsp/rx_demod_am.h"

#include <gnuradio/blocks/control_loop.h>
#include <gnuradio/expj.h>
#include <gnuradio/filter/iir_filter.h>
#include <gnuradio/fxpt_nco.h>
#include <gnuradio/io_signature.h>
#include <gnuradio/math.h>
#include <gnuradio/sync_block.h>
#include <algorithm>
#include <cmath>
#include <complex>

namespace {

using audio_filter = gr::filter::kernel::iir_filter<float, float, double, double>;

audio_filter make_pilot_notch(double sample_rate)
{
    // A 4 Hz wide notch removes the pilot from the difference audio.
    const double omega = 2.0 * M_PI * 25.0 / sample_rate;
    const double alpha = std::sin(omega) * 4.0 / (2.0 * 25.0);
    const double b0 = 1.0 / (1.0 + alpha);
    const double b1 = -2.0 * std::cos(omega) * b0;
    return audio_filter({b0, b1, b0}, {1.0, b1, (1.0 - alpha) * b0}, false);
}

class cquam_decoder : public gr::sync_block
{
public:
    explicit cquam_decoder(float sample_rate)
        : gr::sync_block("rx_demod_cquam",
                         gr::io_signature::make(1, 1, sizeof(gr_complex)),
                         gr::io_signature::make(2, 2, sizeof(float))),
          radians_per_hz(2.0f * (float)M_PI / sample_rate),
          carrier(100.0f * radians_per_hz, 5000.0f * radians_per_hz, -5000.0f * radians_per_hz),
          window_samples(std::lround(0.4f * sample_rate)), // ten pilot cycles
          dc_alpha(-std::expm1(-5.0f * radians_per_hz)),
          blend_step(1.0f / (0.02f * sample_rate)),
          notch(make_pilot_notch(sample_rate))
    {
        pilot.set_freq(25.0f * radians_per_hz);
    }

    int work(int count, gr_vector_const_void_star &inputs, gr_vector_void_star &outputs) override
    {
        const auto *in = static_cast<const gr_complex *>(inputs[0]);
        auto *left = static_cast<float *>(outputs[0]);
        auto *right = static_cast<float *>(outputs[1]);
        for (int n = 0; n < count; ++n) {
            const gr_complex iq = in[n] * gr_expj(-carrier.get_phase());
            const float envelope = std::abs(in[n]);
            dc += dc_alpha * (static_cast<double>(envelope) - dc);
            const float level = std::max(static_cast<float>(dc), 1.0e-10f);

            // The envelope is 1+S and tan(theta) = (D+pilot)/(1+S).
            // At a deep envelope null I approaches zero. Bound the gain
            // and limit the recovered difference relative to the carrier.
            const float difference = iq.real() > 0.0f
                ? gr::clip(iq.imag() / std::max(iq.real(), 0.005f * envelope) * envelope,
                           1.25f * level)
                : 0.0f;
            // In lock the corrected difference has zero mean, even for
            // asymmetric modulation (e.g. programme on the left only).
            const float error = carrier_locked && iq.real() > 0.0f
                ? difference / level : gr::fast_atan2f(iq);
            carrier.advance_loop(error);
            carrier.frequency_limit();
            carrier.phase_wrap();

            const float audio_difference = notch.filter(difference);
            const float pilot_band = difference - audio_difference;
            float sine, cosine;
            pilot.sincos(&sine, &cosine);
            pilot.step();
            pilot_sum += std::complex<double>(cosine, sine) * static_cast<double>(pilot_band);
            envelope_sum += static_cast<double>(envelope);
            in_phase_sum += static_cast<double>(iq.real());
            frequency_sum += static_cast<double>(carrier.get_frequency());
            if (++samples == window_samples)
                update_lock();

            const float sum = envelope - static_cast<float>(dc);
            blend += gr::clip((stereo ? 1.0f : 0.0f) - blend, blend_step);
            const float side = blend * audio_difference;
            left[n] = sum + side;
            right[n] = sum - side;
        }
        return count;
    }

private:
    void update_lock()
    {
        const bool locked = envelope_sum > 0.0 && in_phase_sum > 0.7 * envelope_sum;
        const auto tone = envelope_sum > 0.0 ? (2.0 / envelope_sum) * pilot_sum
                                             : std::complex<double>();
        // The nominal pilot is 4-6% of the carrier. Require a consistent
        // amplitude and phase across two windows before admitting L-R.
        const double amplitude = std::abs(tone);
        stereo = carrier_locked && locked && amplitude > 0.02 && amplitude < 0.09 &&
                 std::abs(tone - previous_tone) < 0.5 * amplitude;
        previous_tone = tone;
        if (locked != carrier_locked) {
            // Acquire quickly, then narrow the loop below the 25 Hz pilot.
            if (locked)
                carrier.set_frequency(frequency_sum / samples);
            carrier.set_loop_bandwidth((locked ? 2.0f : 100.0f) * radians_per_hz);
            carrier_locked = locked;
        }
        samples = 0;
        pilot_sum = {};
        envelope_sum = in_phase_sum = frequency_sum = 0.0;
    }

    const float radians_per_hz;
    gr::blocks::control_loop carrier;
    const int window_samples;
    const double dc_alpha;
    const float blend_step;
    gr::fxpt_nco pilot;
    audio_filter notch;
    double dc = 0.0;
    float blend = 0.0f;
    bool carrier_locked = false;
    bool stereo = false;
    int samples = 0;
    std::complex<double> pilot_sum{}, previous_tone{};
    double envelope_sum = 0.0, in_phase_sum = 0.0, frequency_sum = 0.0;
};

} // namespace

gr::basic_block_sptr make_rx_demod_cquam(float sample_rate)
{
    return gnuradio::get_initial_sptr(new cquam_decoder(sample_rate));
}
