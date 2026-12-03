/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * This file is part of Gqrx.
 *
 * Gqrx is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */
#include "applications/gqrx/tx_sink_session.h"

#include "applications/gqrx/tx_device_descriptor.h"

#include <osmosdr/sink.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <string>

namespace
{

class osmosdr_tx_sink_device final : public tx_sink_device
{
public:
    explicit osmosdr_tx_sink_device(osmosdr::sink::sptr sink)
        : d_sink(sink)
    {
    }

    gr::basic_block_sptr graph_block() const override
    {
        return d_sink;
    }

    double set_sample_rate(double rate) override
    {
        return d_sink->set_sample_rate(rate);
    }

    bool frequency_supported(double frequency_hz,
                             double &tolerance_hz,
                             std::string &error) override
    {
        const osmosdr::freq_range_t range = d_sink->get_freq_range();
        if (range.empty())
        {
            error = "TX device reported an empty frequency range";
            return false;
        }

        const double epsilon =
            std::numeric_limits<double>::epsilon() *
            std::max(1.0, std::abs(frequency_hz)) * 16.0;

        for (const osmosdr::range_t &entry : range)
        {
            if (frequency_hz + epsilon < entry.start() ||
                frequency_hz - epsilon > entry.stop())
                continue;

            // A zero step means the backend advertises continuous tuning.
            // Keep a one-hertz readback allowance for such devices; otherwise
            // accept at most half one advertised tuning step.
            tolerance_hz = entry.step() > 0.0
                ? std::max(1.0, entry.step() / 2.0 + epsilon)
                : std::max(1.0, epsilon);
            error.clear();
            return true;
        }

        error = "requested TX frequency is outside the advertised device range";
        return false;
    }

    double set_center_frequency(double frequency_hz) override
    {
        return d_sink->set_center_freq(frequency_hz);
    }

    bool set_manual_gain(std::string &error) override
    {
        const bool automatic = d_sink->set_gain_mode(false);
        if (automatic)
        {
            error = "TX device remained in automatic gain mode";
            return false;
        }
        error.clear();
        return true;
    }

    bool gain_limits(double &minimum_db,
                     double &maximum_db,
                     double &readback_tolerance_db,
                     std::string &error) override
    {
        const osmosdr::gain_range_t range = d_sink->get_gain_range();
        if (range.empty())
        {
            error = "TX device reported an empty gain range";
            return false;
        }

        minimum_db = range.start();
        maximum_db = range.stop();
        const double step_db = range.step();
        if (!std::isfinite(minimum_db) || !std::isfinite(maximum_db) ||
            maximum_db < minimum_db || !std::isfinite(step_db) ||
            step_db < 0.0)
        {
            error = "TX device reported an invalid gain range";
            return false;
        }

        // A discrete backend may quantize to the nearest advertised step.
        // Continuous ranges (step=0) still get a tiny numeric allowance.
        const double epsilon =
            1.0e-9 * std::max(1.0,
                              std::max(std::abs(minimum_db),
                                       std::abs(maximum_db)));
        readback_tolerance_db = step_db > 0.0
            ? std::max(1.0e-6, step_db / 2.0 + epsilon)
            : std::max(1.0e-6, epsilon);

        error.clear();
        return true;
    }

    double set_gain(double gain_db) override
    {
        return d_sink->set_gain(gain_db);
    }

private:
    osmosdr::sink::sptr d_sink;
};

class osmosdr_tx_sink_factory final : public tx_sink_factory
{
public:
    open_result open(const std::string &descriptor,
                     std::unique_ptr<tx_sink_device> &device,
                     std::string &error) override
    {
        device.reset();
        error.clear();

        try
        {
            // descriptor has already passed tx_device_descriptor's
            // fail-closed normalization. Never call make() with an empty or
            // discovery-only descriptor: gr-osmosdr would enumerate devices
            // and select the first transmitter it finds.
            osmosdr::sink::sptr sink = osmosdr::sink::make(descriptor);
            if (!sink)
            {
                error = "gr-osmosdr returned a null TX sink";
                return open_result::uncertain;
            }

            device.reset(new osmosdr_tx_sink_device(sink));
            return open_result::opened;
        }
        catch (const std::exception &exception)
        {
            // A constructor exception can occur after the backend has opened
            // or configured hardware, so software cannot prove ownership was
            // never taken.
            error = std::string("TX sink open failed: ") + exception.what();
            return open_result::uncertain;
        }
        catch (...)
        {
            error = "TX sink open failed with a non-standard exception";
            return open_result::uncertain;
        }
    }
};

bool finite_positive(double value)
{
    return value > 0.0 && std::isfinite(value);
}

} // namespace

std::unique_ptr<tx_sink_factory> make_osmosdr_tx_sink_factory()
{
    return std::unique_ptr<tx_sink_factory>(new osmosdr_tx_sink_factory());
}

tx_sink_session::tx_sink_session(tx_sink_factory &factory)
    : d_factory(factory),
      d_device(),
      d_descriptor(),
      d_applied()
{
}

tx_sink_session::acquire_result tx_sink_session::acquire(
    const std::string &rx_descriptor,
    const tx_settings &settings,
    std::string &error)
{
    error.clear();

    if (d_device)
    {
        error = "TX sink acquisition requested while a device is already owned";
        return acquire_result::uncertain;
    }

    std::string validation_error;
    if (!settings.validate(validation_error))
    {
        error = validation_error;
        return acquire_result::not_acquired;
    }

    tx_device_identity::backend backend =
        tx_device_identity::backend::unsupported;
    std::string descriptor_error;
    if (!tx_device_descriptor::normalize_for_tx(
            rx_descriptor, d_descriptor, backend, descriptor_error))
    {
        d_descriptor.clear();
        error = descriptor_error;
        return acquire_result::not_acquired;
    }

    std::unique_ptr<tx_sink_device> candidate;
    std::string open_error;
    tx_sink_factory::open_result opened =
        tx_sink_factory::open_result::uncertain;
    try
    {
        opened = d_factory.open(d_descriptor, candidate, open_error);
    }
    catch (const std::exception &exception)
    {
        candidate.reset();
        d_descriptor.clear();
        error = std::string("TX sink factory threw: ") + exception.what();
        return acquire_result::uncertain;
    }
    catch (...)
    {
        candidate.reset();
        d_descriptor.clear();
        error = "TX sink factory threw a non-standard exception";
        return acquire_result::uncertain;
    }

    if (opened == tx_sink_factory::open_result::not_opened && !candidate)
    {
        d_descriptor.clear();
        error = open_error.empty()
            ? "TX sink was not opened"
            : open_error;
        return acquire_result::not_acquired;
    }

    if (opened != tx_sink_factory::open_result::opened || !candidate)
    {
        candidate.reset();
        d_descriptor.clear();
        error = open_error.empty()
            ? "TX sink ownership is uncertain after open"
            : open_error;
        return acquire_result::uncertain;
    }

    d_device = std::move(candidate);

    try
    {
        d_applied.sample_rate =
            d_device->set_sample_rate(settings.sample_rate);
        if (!finite_positive(d_applied.sample_rate))
            return fail_after_open(
                "TX device returned an invalid sample rate", error);

        // Hardware may quantize the requested rate. Validate modulation
        // bandwidth against the actual rate that the baseband must target.
        tx_settings applied_settings = settings;
        applied_settings.sample_rate = d_applied.sample_rate;
        if (!applied_settings.validate(validation_error))
            return fail_after_open(
                std::string("actual TX sample rate is unusable: ") +
                validation_error, error);

        double frequency_tolerance_hz = 0.0;
        std::string frequency_error;
        if (!d_device->frequency_supported(
                settings.frequency_hz,
                frequency_tolerance_hz,
                frequency_error))
            return fail_after_open(
                frequency_error.empty()
                    ? "requested TX frequency is unsupported"
                    : frequency_error,
                error);

        d_applied.frequency_hz =
            d_device->set_center_frequency(settings.frequency_hz);
        if (!finite_positive(d_applied.frequency_hz))
            return fail_after_open(
                "TX device returned an invalid center frequency", error);

        // Validate the readback independently against the advertised range.
        // A coarse tuning step may explain request/readback quantization, but
        // it must never enlarge the hardware's own frequency range.
        double applied_tolerance_hz = 0.0;
        std::string applied_frequency_error;
        if (!d_device->frequency_supported(
                d_applied.frequency_hz,
                applied_tolerance_hz,
                applied_frequency_error))
            return fail_after_open(
                "TX device returned a frequency outside its advertised range",
                error);
        if (!std::isfinite(applied_tolerance_hz) ||
            applied_tolerance_hz < 0.0)
            return fail_after_open(
                "TX device reported invalid frequency metadata for its readback",
                error);

        if (!std::isfinite(frequency_tolerance_hz) ||
            frequency_tolerance_hz < 0.0 ||
            std::abs(d_applied.frequency_hz - settings.frequency_hz) >
                frequency_tolerance_hz)
            return fail_after_open(
                "TX device tuned outside the allowed frequency tolerance",
                error);

        std::string gain_error;
        if (!d_device->set_manual_gain(gain_error))
            return fail_after_open(
                gain_error.empty()
                    ? "failed to put TX device in manual gain mode"
                    : gain_error,
                error);

        double minimum_db = 0.0;
        double maximum_db = 0.0;
        double gain_tolerance_db = 0.0;
        if (!d_device->gain_limits(minimum_db,
                                   maximum_db,
                                   gain_tolerance_db,
                                   gain_error))
            return fail_after_open(
                gain_error.empty()
                    ? "failed to read TX gain limits"
                    : gain_error,
                error);

        if (!std::isfinite(gain_tolerance_db) || gain_tolerance_db < 0.0)
            return fail_after_open(
                "TX device reported an invalid gain readback tolerance",
                error);

        double requested_gain_db = 0.0;
        if (!tx_settings::normalized_gain_to_db(
                settings.tx_gain, minimum_db, maximum_db,
                requested_gain_db))
            return fail_after_open(
                "failed to map normalized TX gain to device range", error);

        d_applied.gain_db = d_device->set_gain(requested_gain_db);

        // Quantization tolerance belongs only to requested-vs-applied
        // comparison. It must never enlarge the device's own advertised
        // min/max range.
        const double range_epsilon =
            1.0e-9 * std::max(
                1.0, std::max(std::abs(minimum_db), std::abs(maximum_db)));
        if (!std::isfinite(d_applied.gain_db) ||
            d_applied.gain_db < minimum_db - range_epsilon ||
            d_applied.gain_db > maximum_db + range_epsilon)
            return fail_after_open(
                "TX device returned gain outside its advertised range", error);

        if (std::abs(d_applied.gain_db - requested_gain_db) >
            gain_tolerance_db)
            return fail_after_open(
                "TX device did not apply the requested gain within tolerance",
                error);
    }
    catch (const std::exception &exception)
    {
        return fail_after_open(
            std::string("TX sink configuration threw: ") + exception.what(),
            error);
    }
    catch (...)
    {
        return fail_after_open(
            "TX sink configuration threw a non-standard exception", error);
    }

    error.clear();
    return acquire_result::acquired;
}

tx_sink_session::acquire_result tx_sink_session::fail_after_open(
    const std::string &message,
    std::string &error)
{
    // Dropping the software handle is necessary cleanup, but it cannot prove
    // that a backend did not leave hardware keyed or otherwise partially
    // configured. The transition controller must therefore fail closed.
    d_device.reset();
    d_descriptor.clear();
    d_applied = applied_configuration();
    error = message;
    return acquire_result::uncertain;
}

void tx_sink_session::release()
{
    d_device.reset();
    d_descriptor.clear();
    d_applied = applied_configuration();
}

bool tx_sink_session::owns_device() const
{
    return static_cast<bool>(d_device);
}

gr::basic_block_sptr tx_sink_session::graph_block() const
{
    return d_device ? d_device->graph_block() : gr::basic_block_sptr();
}

const std::string &tx_sink_session::descriptor() const
{
    return d_descriptor;
}

const tx_sink_session::applied_configuration &tx_sink_session::applied() const
{
    return d_applied;
}
