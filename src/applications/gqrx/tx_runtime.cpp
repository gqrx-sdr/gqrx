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
#include "applications/gqrx/tx_runtime.h"

#include "applications/gqrx/tx_device_descriptor.h"

#include <chrono>
#include <exception>

tx_runtime::tx_runtime(tx_rx_session &rx,
                       tx_sink_session &sink,
                       tx_audio_feed &audio)
    : d_rx(rx),
      d_sink(sink),
      d_audio(audio),
      d_graph(),
      d_transition(*this),
      d_settings(),
      d_limits(),
      d_rx_state(),
      d_epoch(),
      d_have_snapshot(false)
{
}

bool tx_runtime::set_settings(const tx_settings &settings,
                              std::string &error)
{
    error.clear();
    if (d_transition.current_state() != tx_transition::state::rx ||
        d_transition.owner() != tx_transition::no_owner)
    {
        error = "TX settings cannot change while PTT owns hardware";
        return false;
    }

    if (!settings.validate(error))
        return false;

    d_settings = settings;
    return true;
}

const tx_settings &tx_runtime::settings() const
{
    return d_settings;
}

bool tx_runtime::set_limits(const limits &value,
                            std::string &error)
{
    error.clear();
    if (d_transition.current_state() != tx_transition::state::rx ||
        d_transition.owner() != tx_transition::no_owner)
    {
        error = "TX runtime limits cannot change while PTT owns hardware";
        return false;
    }

    if (value.audio_capacity_samples == 0U ||
        value.audio_prefill_samples > value.audio_capacity_samples ||
        value.prefill_timeout_ms == 0U)
    {
        error = "TX runtime audio limits are invalid";
        return false;
    }

    d_limits = value;
    return true;
}

const tx_runtime::limits &tx_runtime::runtime_limits() const
{
    return d_limits;
}

bool tx_runtime::key(tx_transition::owner_id owner)
{
    return d_transition.key(owner);
}

bool tx_runtime::unkey(tx_transition::owner_id owner)
{
    return d_transition.unkey(owner);
}

bool tx_runtime::shutdown_tx_resources(std::string &error)
{
    error.clear();

    // Detach the finite software epoch first. This is a non-blocking pointer
    // swap and prevents new microphone samples from entering a graph that is
    // being stopped.
    d_audio.detach();

    std::string abort_error;
    if (!d_graph.abort(abort_error))
    {
        error = abort_error.empty()
            ? "TX graph abort failed during shutdown"
            : abort_error;
        return false;
    }

    if (d_graph.running())
    {
        error = "TX graph remains running after shutdown abort";
        return false;
    }

    d_graph.release();
    d_sink.release();
    d_epoch.reset();
    return true;
}

tx_transition::state tx_runtime::state() const
{
    return d_transition.current_state();
}

tx_transition::owner_id tx_runtime::owner() const
{
    return d_transition.owner();
}

const std::string &tx_runtime::last_error() const
{
    return d_transition.last_error();
}

bool tx_runtime::prepare_tx(std::string &error)
{
    error.clear();
    if (d_graph.running() || d_sink.owns_device())
    {
        error = "stale TX ownership exists before PTT preflight";
        return false;
    }

    clear_epoch();
    d_rx_state = receiver::input_source_state();
    d_have_snapshot = false;

    if (!d_settings.validate(error))
        return false;

    // Capture is already running before key() enters this preflight. Attach a
    // fresh bounded in-memory epoch before the live RX readbacks so microphone
    // samples spoken while snapshotting device state are retained too. This
    // still performs no SDR stop/release/open/configuration side effect.
    try
    {
        tx_audio_epoch_state_sptr epoch = make_tx_audio_epoch_state(
            d_limits.audio_capacity_samples,
            d_limits.audio_prefill_samples);

        std::string audio_error;
        if (!d_audio.attach(epoch, audio_error))
        {
            error = audio_error.empty()
                ? "microphone capture could not attach to the TX pre-roll epoch"
                : audio_error;
            return false;
        }

        d_epoch = epoch;
    }
    catch (const std::exception &exception)
    {
        d_audio.detach();
        d_epoch.reset();
        error = std::string("TX microphone pre-roll setup threw: ") +
                exception.what();
        return false;
    }
    catch (...)
    {
        d_audio.detach();
        d_epoch.reset();
        error = "TX microphone pre-roll setup threw a non-standard exception";
        return false;
    }

    receiver::input_source_state snapshot;
    try
    {
        if (!d_rx.snapshot(snapshot, error))
        {
            clear_epoch();
            return false;
        }

        // Same-device capability is qualified before RX stops. Unsupported or
        // ambiguous descriptors discard this request's pre-roll and leave RX
        // ownership completely untouched.
        std::string normalized;
        tx_device_identity::backend backend =
            tx_device_identity::backend::unsupported;
        if (!tx_device_descriptor::normalize_for_tx(
                snapshot.descriptor, normalized, backend, error))
        {
            clear_epoch();
            return false;
        }
    }
    catch (...)
    {
        clear_epoch();
        throw;
    }

    d_rx_state = snapshot;
    d_have_snapshot = true;
    return true;
}

bool tx_runtime::stop_rx(std::string &error)
{
    if (!d_have_snapshot)
    {
        error = "RX stop requested without a PTT snapshot";
        return false;
    }

    if (!d_rx_state.was_running)
    {
        error.clear();
        return true;
    }

    try
    {
        const bool ok = d_rx.stop(error);
        if (!ok)
            clear_epoch();
        return ok;
    }
    catch (...)
    {
        // No TX sink has been opened yet. Drop only the microphone pre-roll
        // epoch, then preserve the original exception for tx_transition to
        // classify the RX state conservatively as faulted/uncertain.
        clear_epoch();
        throw;
    }
}

bool tx_runtime::release_rx(std::string &error)
{
    if (!d_have_snapshot)
    {
        error = "RX release requested without a PTT snapshot";
        return false;
    }

    try
    {
        const bool ok = d_rx.release(d_rx_state, error);
        if (!ok)
            clear_epoch();
        return ok;
    }
    catch (...)
    {
        // Release may have partially changed RX ownership, but TX acquisition
        // has not begun. Detaching the software pre-roll is therefore safe;
        // the exception itself still reaches tx_transition and enters FAULT.
        clear_epoch();
        throw;
    }
}

tx_transition_ops::acquire_result tx_runtime::acquire_tx(std::string &error)
{
    error.clear();
    if (!d_have_snapshot)
    {
        error = "TX acquisition requested without a PTT snapshot";
        return acquire_result::not_acquired;
    }
    if (!d_epoch)
    {
        error = "TX acquisition requested without a microphone pre-roll epoch";
        return acquire_result::not_acquired;
    }

    const tx_sink_session::acquire_result sink_result =
        d_sink.acquire(d_rx_state.descriptor, d_settings, error);

    if (sink_result == tx_sink_session::acquire_result::not_acquired)
    {
        clear_epoch();
        return acquire_result::not_acquired;
    }
    if (sink_result != tx_sink_session::acquire_result::acquired)
    {
        clear_epoch();
        return acquire_result::uncertain;
    }

    try
    {
        if (!d_graph.build(
                d_settings,
                d_sink.applied().sample_rate,
                d_sink.graph_block(),
                d_epoch,
                error))
        {
            clear_epoch();
            if (error.empty())
                error = "TX graph construction failed after sink acquisition";
            return acquire_result::uncertain;
        }
    }
    catch (const std::exception &exception)
    {
        clear_epoch();
        error = std::string("TX runtime acquisition threw: ") +
                exception.what();
        return acquire_result::uncertain;
    }
    catch (...)
    {
        clear_epoch();
        error = "TX runtime acquisition threw a non-standard exception";
        return acquire_result::uncertain;
    }

    return acquire_result::acquired;
}

bool tx_runtime::start_tx(std::string &error)
{
    error.clear();
    if (!d_epoch || !d_graph.built())
    {
        error = "TX start requested without a built epoch";
        return false;
    }

    if (!d_epoch->wait_for_prefill(
            std::chrono::milliseconds(d_limits.prefill_timeout_ms)))
    {
        error = "TX microphone prefill timed out";
        return false;
    }

    return d_graph.start(error);
}

bool tx_runtime::stop_tx(std::string &error)
{
    error.clear();
    if (!d_graph.built())
        return true;
    if (!d_graph.running())
        return true;
    return d_graph.finish(error);
}

bool tx_runtime::abort_tx(std::string &error)
{
    error.clear();
    if (!d_graph.built())
        return true;
    return d_graph.abort(error);
}

bool tx_runtime::release_tx(std::string &error)
{
    error.clear();

    // detach() must be a non-blocking epoch pointer swap. The capture backend
    // itself is deliberately outside the RF-off path.
    d_audio.detach();

    if (d_graph.running())
    {
        error = "TX graph is still running during release";
        return false;
    }

    d_graph.release();
    d_sink.release();
    d_epoch.reset();
    return true;
}

tx_transition_ops::acquire_result tx_runtime::acquire_rx(std::string &error)
{
    if (!d_have_snapshot)
    {
        error = "RX reacquisition requested without saved state";
        return acquire_result::uncertain;
    }
    return d_rx.restore(d_rx_state, error);
}

bool tx_runtime::start_rx(std::string &error)
{
    if (!d_have_snapshot)
    {
        error = "RX restart requested without saved state";
        return false;
    }

    bool ok = true;
    if (d_rx_state.was_running)
        ok = d_rx.start(error);
    else
        error.clear();

    if (ok)
    {
        d_have_snapshot = false;
        d_rx_state = receiver::input_source_state();
    }
    return ok;
}

void tx_runtime::clear_epoch()
{
    d_audio.detach();
    if (!d_graph.running())
        d_graph.release();
    d_sink.release();
    d_epoch.reset();
}
