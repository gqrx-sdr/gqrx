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
#ifndef TX_AUDIO_CAPTURE_H
#define TX_AUDIO_CAPTURE_H

#include "applications/gqrx/tx_runtime.h"

#include <gnuradio/basic_block.h>
#include <gnuradio/sync_block.h>
#include <gnuradio/top_block.h>

#include <memory>
#include <mutex>
#include <string>

class tx_audio_router;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<tx_audio_router> tx_audio_router_sptr;
#else
typedef std::shared_ptr<tx_audio_router> tx_audio_router_sptr;
#endif

tx_audio_router_sptr make_tx_audio_router();

/**
 * Persistent microphone router.
 *
 * The capture scheduler may run independently of PTT. attach()/detach() only
 * swap the destination epoch under a short mutex and therefore do not stop,
 * close, or wait for an audio backend.
 */
class tx_audio_router : public gr::sync_block, public tx_audio_feed
{
    friend tx_audio_router_sptr make_tx_audio_router();

protected:
    tx_audio_router();

public:
    ~tx_audio_router() override;

    bool attach(const tx_audio_epoch_state_sptr &epoch,
                std::string &error) override;
    void detach() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    std::mutex d_mutex;
    tx_audio_epoch_state_sptr d_epoch;
};

/**
 * Microphone capture graph whose teardown is outside the RF-off transition.
 *
 * Capture is opened before RX ownership changes and may remain running during
 * one TX epoch. After RX has been restored, the worker may stop this graph to
 * release the microphone. PTT RF-off itself only detaches the router epoch and
 * never waits for audio-backend teardown.
 */
class tx_audio_capture : public tx_audio_feed
{
public:
    tx_audio_capture();
    ~tx_audio_capture();

    bool start(const std::string &device, std::string &error);
    bool stop(std::string &error);
    bool running() const;

    bool attach(const tx_audio_epoch_state_sptr &epoch,
                std::string &error) override;
    void detach() override;

protected:
    // Scheduler hooks are virtual only so failure-path tests can inject
    // deterministic GNU Radio start/stop exceptions.
    virtual void start_graph();
    virtual void stop_graph();
    virtual void wait_graph();

private:
    gr::top_block_sptr d_top;
    gr::basic_block_sptr d_source;
    tx_audio_router_sptr d_router;
    bool d_running;
    bool d_cleanup_pending;
};

#endif // TX_AUDIO_CAPTURE_H
