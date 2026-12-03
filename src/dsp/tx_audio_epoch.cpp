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
#include "dsp/tx_audio_epoch.h"

#include <gnuradio/block.h>
#include <gnuradio/io_signature.h>

#include <algorithm>
#include <stdexcept>

tx_audio_epoch_state::tx_audio_epoch_state(std::size_t capacity_samples,
                                           std::size_t prefill_samples)
    : d_capacity(capacity_samples),
      d_prefill(prefill_samples),
      d_ring(capacity_samples, 0.0f),
      d_head(0U),
      d_size(0U),
      d_prefill_reached(prefill_samples == 0U),
      d_phase(phase::accepting),
      d_tail_remaining(0U),
      d_peak_queued(0U),
      d_dropped_overflow(0U),
      d_ignored_after_release(0U),
      d_underflow_silence(0U),
      d_payload_at_release(0U)
{
    if (capacity_samples == 0U)
        throw std::invalid_argument("TX audio epoch capacity must be non-zero");
    if (prefill_samples > capacity_samples)
        throw std::invalid_argument(
            "TX audio epoch prefill cannot exceed capacity");
}

void tx_audio_epoch_state::drop_oldest_locked(std::size_t count)
{
    const std::size_t drop = std::min(count, d_size);
    d_head = (d_head + drop) % d_capacity;
    d_size -= drop;
    d_dropped_overflow += drop;
}

void tx_audio_epoch_state::push_locked(const float *samples, std::size_t count)
{
    if (count >= d_capacity)
    {
        // Keep the newest capacity-sized suffix. This bounds latency: when the
        // producer outruns TX, old speech is discarded before new speech.
        d_dropped_overflow += d_size + (count - d_capacity);
        d_head = 0U;
        d_size = d_capacity;
        const float *tail = samples + (count - d_capacity);
        std::copy(tail, tail + d_capacity, d_ring.begin());
        d_peak_queued = d_capacity;
        return;
    }

    if (d_size + count > d_capacity)
        drop_oldest_locked(d_size + count - d_capacity);

    std::size_t tail = (d_head + d_size) % d_capacity;
    for (std::size_t i = 0; i < count; ++i)
    {
        d_ring[tail] = samples[i];
        tail = (tail + 1U) % d_capacity;
    }
    d_size += count;
    d_peak_queued = std::max(d_peak_queued, d_size);
}

std::size_t tx_audio_epoch_state::push(const float *samples,
                                       std::size_t count)
{
    if (count > 0U && samples == nullptr)
        throw std::invalid_argument("TX audio push received a null buffer");

    std::lock_guard<std::mutex> lock(d_mutex);
    if (d_phase != phase::accepting)
    {
        d_ignored_after_release += count;
        return 0U;
    }

    if (count == 0U)
        return 0U;

    push_locked(samples, count);
    if (!d_prefill_reached && d_size >= d_prefill)
    {
        d_prefill_reached = true;
        d_cv.notify_all();
    }
    return count;
}

float tx_audio_epoch_state::pop_one_locked()
{
    const float sample = d_ring[d_head];
    d_head = (d_head + 1U) % d_capacity;
    --d_size;
    return sample;
}

bool tx_audio_epoch_state::wait_for_prefill(
    std::chrono::milliseconds timeout)
{
    std::unique_lock<std::mutex> lock(d_mutex);
    d_cv.wait_for(lock, timeout, [this]() {
        return d_prefill_reached || d_phase != phase::accepting;
    });
    return d_prefill_reached;
}

bool tx_audio_epoch_state::request_drain(std::size_t tail_samples)
{
    std::lock_guard<std::mutex> lock(d_mutex);

    if (d_phase != phase::accepting)
        return true;

    d_payload_at_release = d_size;
    d_tail_remaining = tail_samples;

    if (d_size != 0U)
        d_phase = phase::finishing_payload;
    else if (d_tail_remaining != 0U)
        d_phase = phase::draining_tail;
    else
        d_phase = phase::drained;

    // Wake both prefill waiters (release-before-ready) and drain waiters.
    d_cv.notify_all();
    return true;
}

void tx_audio_epoch_state::advance_release_phase_locked()
{
    if (d_phase == phase::finishing_payload && d_size == 0U)
        d_phase = d_tail_remaining == 0U
            ? phase::drained
            : phase::draining_tail;

    if (d_phase == phase::draining_tail && d_tail_remaining == 0U)
        d_phase = phase::drained;

    if (d_phase == phase::drained)
        d_cv.notify_all();
}

std::size_t tx_audio_epoch_state::produce(float *output,
                                          std::size_t count)
{
    if (count > 0U && output == nullptr)
        throw std::invalid_argument("TX audio produce received a null buffer");

    std::lock_guard<std::mutex> lock(d_mutex);

    if (count == 0U || d_phase == phase::drained)
        return 0U;

    std::size_t produced = 0U;

    if (d_phase == phase::accepting)
    {
        if (!d_prefill_reached && d_size >= d_prefill)
            d_prefill_reached = true;

        if (!d_prefill_reached)
        {
            std::fill(output, output + count, 0.0f);
            d_underflow_silence += count;
            return count;
        }

        const std::size_t payload = std::min(count, d_size);
        for (std::size_t i = 0; i < payload; ++i)
            output[produced++] = pop_one_locked();

        if (produced < count)
        {
            const std::size_t silence = count - produced;
            std::fill(output + produced, output + count, 0.0f);
            d_underflow_silence += silence;
            produced = count;
        }
        return produced;
    }

    while (produced < count && d_phase != phase::drained)
    {
        if (d_phase == phase::finishing_payload)
        {
            while (produced < count && d_size != 0U)
                output[produced++] = pop_one_locked();

            advance_release_phase_locked();
            continue;
        }

        if (d_phase == phase::draining_tail)
        {
            const std::size_t zeros =
                std::min(count - produced, d_tail_remaining);
            std::fill(output + produced, output + produced + zeros, 0.0f);
            produced += zeros;
            d_tail_remaining -= zeros;
            advance_release_phase_locked();
            continue;
        }
    }

    return produced;
}

bool tx_audio_epoch_state::wait_for_drain(
    std::chrono::milliseconds timeout)
{
    std::unique_lock<std::mutex> lock(d_mutex);
    return d_cv.wait_for(lock, timeout, [this]() {
        return d_phase == phase::drained;
    });
}

tx_audio_epoch_state::phase tx_audio_epoch_state::current_phase() const
{
    std::lock_guard<std::mutex> lock(d_mutex);
    return d_phase;
}

tx_audio_epoch_state::statistics tx_audio_epoch_state::snapshot() const
{
    std::lock_guard<std::mutex> lock(d_mutex);
    statistics result;
    result.queued_samples = d_size;
    result.peak_queued_samples = d_peak_queued;
    result.dropped_overflow_samples = d_dropped_overflow;
    result.ignored_after_release_samples = d_ignored_after_release;
    result.underflow_silence_samples = d_underflow_silence;
    result.payload_samples_at_release = d_payload_at_release;
    result.tail_samples_remaining = d_tail_remaining;
    result.prefill_reached = d_prefill_reached;
    result.current_phase = d_phase;
    return result;
}

tx_audio_epoch_state_sptr make_tx_audio_epoch_state(
    std::size_t capacity_samples,
    std::size_t prefill_samples)
{
    return std::make_shared<tx_audio_epoch_state>(
        capacity_samples, prefill_samples);
}

tx_audio_ingress_sptr make_tx_audio_ingress(
    const tx_audio_epoch_state_sptr &state)
{
    if (!state)
        throw std::invalid_argument("TX audio ingress requires epoch state");
    return gnuradio::get_initial_sptr(new tx_audio_ingress(state));
}

tx_audio_source_sptr make_tx_audio_source(
    const tx_audio_epoch_state_sptr &state)
{
    if (!state)
        throw std::invalid_argument("TX audio source requires epoch state");
    return gnuradio::get_initial_sptr(new tx_audio_source(state));
}

tx_audio_ingress::tx_audio_ingress(const tx_audio_epoch_state_sptr &state)
    : gr::sync_block("tx_audio_ingress",
                     gr::io_signature::make(1, 1, sizeof(float)),
                     gr::io_signature::make(0, 0, 0)),
      d_state(state)
{
}

tx_audio_ingress::~tx_audio_ingress() = default;

int tx_audio_ingress::work(int noutput_items,
                           gr_vector_const_void_star &input_items,
                           gr_vector_void_star &)
{
    const float *input = static_cast<const float *>(input_items[0]);
    d_state->push(input, static_cast<std::size_t>(noutput_items));
    return noutput_items;
}

tx_audio_source::tx_audio_source(const tx_audio_epoch_state_sptr &state)
    : gr::sync_block("tx_audio_source",
                     gr::io_signature::make(0, 0, 0),
                     gr::io_signature::make(1, 1, sizeof(float))),
      d_state(state)
{
}

tx_audio_source::~tx_audio_source() = default;

int tx_audio_source::work(int noutput_items,
                          gr_vector_const_void_star &,
                          gr_vector_void_star &output_items)
{
    float *output = static_cast<float *>(output_items[0]);
    const std::size_t produced =
        d_state->produce(output, static_cast<std::size_t>(noutput_items));

    return produced == 0U
        ? gr::block::WORK_DONE
        : static_cast<int>(produced);
}
