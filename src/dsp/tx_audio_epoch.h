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
#ifndef TX_AUDIO_EPOCH_H
#define TX_AUDIO_EPOCH_H

#include <gnuradio/sync_block.h>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

/**
 * Thread-safe, one-PTT-epoch audio jitter buffer.
 *
 * Microphone capture writes into a bounded ring. The TX-side source drains the
 * ring at the RF graph's pace and emits silence on underflow. On release, new
 * microphone samples are rejected, all already-captured payload is preserved,
 * then exactly tail_samples zeros are emitted before the epoch reaches EOF.
 *
 * A new object is required for every successful key transition. This is what
 * prevents software audio from leaking between PTT epochs.
 */
class tx_audio_epoch_state
{
public:
    enum class phase {
        accepting,
        finishing_payload,
        draining_tail,
        drained
    };

    struct statistics {
        std::size_t queued_samples = 0U;
        std::size_t peak_queued_samples = 0U;
        std::size_t dropped_overflow_samples = 0U;
        std::size_t ignored_after_release_samples = 0U;
        std::size_t underflow_silence_samples = 0U;
        std::size_t payload_samples_at_release = 0U;
        std::size_t tail_samples_remaining = 0U;
        bool prefill_reached = false;
        phase current_phase = phase::accepting;
    };

    tx_audio_epoch_state(std::size_t capacity_samples,
                         std::size_t prefill_samples);

    std::size_t push(const float *samples, std::size_t count);

    bool request_drain(std::size_t tail_samples);

    /**
     * Wait until the configured prefill threshold has actually been captured.
     * Returns false on timeout or if release begins before prefill.
     */
    bool wait_for_prefill(std::chrono::milliseconds timeout);

    /**
     * Produce up to count TX audio samples.
     *
     * While accepting, output is continuous: queued microphone samples are
     * used when available and silence fills underflow. After request_drain(),
     * the function returns fewer than count only at the finite epoch boundary.
     * A return value of zero means the epoch is fully drained.
     */
    std::size_t produce(float *output, std::size_t count);

    bool wait_for_drain(std::chrono::milliseconds timeout);

    phase current_phase() const;
    statistics snapshot() const;

private:
    void drop_oldest_locked(std::size_t count);
    void push_locked(const float *samples, std::size_t count);
    float pop_one_locked();
    void advance_release_phase_locked();

    const std::size_t d_capacity;
    const std::size_t d_prefill;
    std::vector<float> d_ring;
    std::size_t d_head;
    std::size_t d_size;
    bool d_prefill_reached;

    phase d_phase;
    std::size_t d_tail_remaining;

    std::size_t d_peak_queued;
    std::size_t d_dropped_overflow;
    std::size_t d_ignored_after_release;
    std::size_t d_underflow_silence;
    std::size_t d_payload_at_release;

    mutable std::mutex d_mutex;
    std::condition_variable d_cv;
};

typedef std::shared_ptr<tx_audio_epoch_state> tx_audio_epoch_state_sptr;

tx_audio_epoch_state_sptr make_tx_audio_epoch_state(
    std::size_t capacity_samples,
    std::size_t prefill_samples);

class tx_audio_ingress;
class tx_audio_source;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<tx_audio_ingress> tx_audio_ingress_sptr;
typedef boost::shared_ptr<tx_audio_source> tx_audio_source_sptr;
#else
typedef std::shared_ptr<tx_audio_ingress> tx_audio_ingress_sptr;
typedef std::shared_ptr<tx_audio_source> tx_audio_source_sptr;
#endif

tx_audio_ingress_sptr make_tx_audio_ingress(
    const tx_audio_epoch_state_sptr &state);
tx_audio_source_sptr make_tx_audio_source(
    const tx_audio_epoch_state_sptr &state);

class tx_audio_ingress : public gr::sync_block
{
    friend tx_audio_ingress_sptr make_tx_audio_ingress(
        const tx_audio_epoch_state_sptr &);

protected:
    explicit tx_audio_ingress(const tx_audio_epoch_state_sptr &state);

public:
    ~tx_audio_ingress() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    tx_audio_epoch_state_sptr d_state;
};

class tx_audio_source : public gr::sync_block
{
    friend tx_audio_source_sptr make_tx_audio_source(
        const tx_audio_epoch_state_sptr &);

protected:
    explicit tx_audio_source(const tx_audio_epoch_state_sptr &state);

public:
    ~tx_audio_source() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    tx_audio_epoch_state_sptr d_state;
};

#endif // TX_AUDIO_EPOCH_H
