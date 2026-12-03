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
#include "applications/gqrx/tx_audio_capture.h"

#include <gnuradio/audio/source.h>
#include <gnuradio/io_signature.h>

#include <exception>

tx_audio_router_sptr make_tx_audio_router()
{
    return gnuradio::get_initial_sptr(new tx_audio_router());
}

tx_audio_router::tx_audio_router()
    : gr::sync_block("tx_audio_router",
                     gr::io_signature::make(1, 1, sizeof(float)),
                     gr::io_signature::make(0, 0, 0)),
      d_mutex(),
      d_epoch()
{
}

tx_audio_router::~tx_audio_router() = default;

bool tx_audio_router::attach(const tx_audio_epoch_state_sptr &epoch,
                             std::string &error)
{
    error.clear();
    if (!epoch)
    {
        error = "TX audio router cannot attach a null epoch";
        return false;
    }

    std::lock_guard<std::mutex> lock(d_mutex);
    if (d_epoch && d_epoch != epoch)
    {
        error = "TX audio router already has an attached epoch";
        return false;
    }

    d_epoch = epoch;
    return true;
}

void tx_audio_router::detach()
{
    std::lock_guard<std::mutex> lock(d_mutex);
    d_epoch.reset();
}

int tx_audio_router::work(int noutput_items,
                          gr_vector_const_void_star &input_items,
                          gr_vector_void_star &)
{
    const float *input =
        static_cast<const float *>(input_items[0]);

    {
        // Keep the router mutex through the bounded in-memory push so detach()
        // is linearizable: after detach returns, this epoch cannot receive a
        // later scheduler block. This never waits for or controls the audio
        // backend itself.
        std::lock_guard<std::mutex> lock(d_mutex);
        if (d_epoch)
            d_epoch->push(input, static_cast<std::size_t>(noutput_items));
    }

    // Capture remains continuously consumable even while no PTT epoch is
    // attached. Discarding here prevents backpressure into the audio backend.
    return noutput_items;
}

tx_audio_capture::tx_audio_capture()
    : d_top(),
      d_source(),
      d_router(make_tx_audio_router()),
      d_running(false),
      d_cleanup_pending(false)
{
}

tx_audio_capture::~tx_audio_capture()
{
    std::string ignored;
    stop(ignored);
}

bool tx_audio_capture::start(const std::string &device,
                             std::string &error)
{
    error.clear();

    // A previous start/stop failure may have left scheduler side effects.
    // Retry cleanup before treating the capture as reusable or replacing it.
    if (d_cleanup_pending)
    {
        std::string cleanup_error;
        if (!stop(cleanup_error))
        {
            error = "previous TX microphone capture cleanup is still incomplete";
            if (!cleanup_error.empty())
                error += ": " + cleanup_error;
            return false;
        }
    }

    if (d_running)
        return true;

    bool start_attempted = false;
    try
    {
        d_top = gr::make_top_block("gqrx tx audio capture");
        d_source = gr::audio::source::make(
            static_cast<int>(tx_baseband::modulation_rate),
            device,
            false);
        d_top->connect(d_source, 0, d_router, 0);

        // start() may throw after scheduler side effects. Remember the attempt
        // so failure cleanup does not drop the last graph reference while a
        // capture scheduler could still be live.
        start_attempted = true;
        start_graph();
        d_running = true;
        d_cleanup_pending = false;
        return true;
    }
    catch (const std::exception &exception)
    {
        error = std::string("TX microphone capture start failed: ") +
                exception.what();
    }
    catch (...)
    {
        error = "TX microphone capture start failed with a non-standard exception";
    }

    if (start_attempted && d_top)
    {
        try
        {
            stop_graph();
            wait_graph();
            d_cleanup_pending = false;
        }
        catch (const std::exception &exception)
        {
            error += std::string("; capture cleanup failed: ") +
                     exception.what();
            // start() may already have created scheduler side effects. Keep
            // the graph and source alive so stop() can retry instead of
            // destroying objects that may still be referenced by a worker.
            d_cleanup_pending = true;
            return false;
        }
        catch (...)
        {
            error += "; capture cleanup failed with a non-standard exception";
            d_cleanup_pending = true;
            return false;
        }
    }

    d_running = false;
    d_cleanup_pending = false;
    d_source.reset();
    d_top.reset();
    return false;
}

bool tx_audio_capture::stop(std::string &error)
{
    error.clear();
    detach();

    if (!d_top)
    {
        d_running = false;
        d_cleanup_pending = false;
        d_source.reset();
        return true;
    }

    try
    {
        if (d_running || d_cleanup_pending)
        {
            stop_graph();
            wait_graph();
        }
        d_running = false;
        d_cleanup_pending = false;
        d_source.reset();
        d_top.reset();
        return true;
    }
    catch (const std::exception &exception)
    {
        error = std::string("TX microphone capture stop failed: ") +
                exception.what();
    }
    catch (...)
    {
        error = "TX microphone capture stop failed with a non-standard exception";
    }

    // Retain the graph after an uncertain stop so shutdown or a later start
    // can retry stop()/wait() before replacing the scheduler-owned objects.
    d_cleanup_pending = true;
    return false;
}

void tx_audio_capture::start_graph()
{
    d_top->start();
}

void tx_audio_capture::stop_graph()
{
    d_top->stop();
}

void tx_audio_capture::wait_graph()
{
    d_top->wait();
}

bool tx_audio_capture::running() const
{
    // Cleanup-pending means scheduler state is uncertain, even if the last
    // confirmed healthy capture had previously been marked running.
    return d_running && !d_cleanup_pending;
}

bool tx_audio_capture::attach(const tx_audio_epoch_state_sptr &epoch,
                              std::string &error)
{
    if (!running())
    {
        error = "TX microphone capture is not running";
        return false;
    }
    return d_router->attach(epoch, error);
}

void tx_audio_capture::detach()
{
    d_router->detach();
}
