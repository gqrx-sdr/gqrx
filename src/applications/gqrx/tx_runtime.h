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
#ifndef TX_RUNTIME_H
#define TX_RUNTIME_H

#include "applications/gqrx/receiver.h"
#include "applications/gqrx/tx_graph_session.h"
#include "applications/gqrx/tx_sink_session.h"
#include "applications/gqrx/tx_transition.h"

#include <cstddef>
#include <string>

/** Narrow RX ownership boundary used by the TX runtime. */
class tx_rx_session
{
public:
    virtual ~tx_rx_session() {}

    virtual bool snapshot(receiver::input_source_state &state,
                          std::string &error) = 0;
    virtual bool stop(std::string &error) = 0;
    virtual bool release(const receiver::input_source_state &state,
                         std::string &error) = 0;
    virtual tx_transition_ops::acquire_result restore(
        const receiver::input_source_state &state,
        std::string &error) = 0;
    virtual bool start(std::string &error) = 0;
};

/** Production RX ownership adapter. */
class receiver_tx_session : public tx_rx_session
{
public:
    explicit receiver_tx_session(receiver &rx);

    bool snapshot(receiver::input_source_state &state,
                  std::string &error) override;
    bool stop(std::string &error) override;
    bool release(const receiver::input_source_state &state,
                 std::string &error) override;
    tx_transition_ops::acquire_result restore(
        const receiver::input_source_state &state,
        std::string &error) override;
    bool start(std::string &error) override;

private:
    receiver &d_rx;
};

/**
 * Non-blocking attachment point for persistent microphone capture.
 *
 * attach()/detach() only change the current destination epoch. They must not
 * open, stop, or wait for an audio device, so RF-off never depends on audio
 * backend teardown.
 */
class tx_audio_feed
{
public:
    virtual ~tx_audio_feed() {}

    virtual bool attach(const tx_audio_epoch_state_sptr &epoch,
                        std::string &error) = 0;
    virtual void detach() = 0;
};

/**
 * Serialized half-duplex ownership coordinator.
 *
 * key()/unkey() are synchronous and therefore must be called from a worker
 * once integrated with Qt/rigctl. The transition state machine remains the
 * sole authority for RX/TX ownership.
 */
class tx_runtime : private tx_transition_ops
{
public:
    struct limits {
        // The same bounded ring provides software pre-roll during RX->TX
        // handoff and active-epoch buffering. Overflow drops oldest samples
        // to cap latency rather than growing without bound.
        std::size_t audio_capacity_samples = 4800U; // 100 ms @ 48 kHz
        std::size_t audio_prefill_samples = 960U;   // 20 ms @ 48 kHz
        unsigned int prefill_timeout_ms = 250U;
    };

    tx_runtime(tx_rx_session &rx,
               tx_sink_session &sink,
               tx_audio_feed &audio);

    bool set_settings(const tx_settings &settings, std::string &error);
    const tx_settings &settings() const;

    bool set_limits(const limits &value, std::string &error);
    const limits &runtime_limits() const;

    bool key(tx_transition::owner_id owner);
    bool unkey(tx_transition::owner_id owner);

    /**
     * Terminal shutdown cleanup. This does not recover RX or change the
     * transition state; callers must not reuse the runtime afterwards.
     *
     * RF graph abort/release is deliberately separate from microphone-device
     * teardown so an audio backend cannot delay the first RF-off attempt.
     */
    bool shutdown_tx_resources(std::string &error);

    tx_transition::state state() const;
    tx_transition::owner_id owner() const;
    const std::string &last_error() const;

private:
    bool prepare_tx(std::string &error) override;
    bool stop_rx(std::string &error) override;
    bool release_rx(std::string &error) override;
    acquire_result acquire_tx(std::string &error) override;
    bool start_tx(std::string &error) override;
    bool stop_tx(std::string &error) override;
    bool abort_tx(std::string &error) override;
    bool release_tx(std::string &error) override;
    acquire_result acquire_rx(std::string &error) override;
    bool start_rx(std::string &error) override;

    void clear_epoch();

    tx_rx_session &d_rx;
    tx_sink_session &d_sink;
    tx_audio_feed &d_audio;
    tx_graph_session d_graph;
    tx_transition d_transition;

    tx_settings d_settings;
    limits d_limits;
    receiver::input_source_state d_rx_state;
    tx_audio_epoch_state_sptr d_epoch;
    bool d_have_snapshot;
};

#endif // TX_RUNTIME_H
