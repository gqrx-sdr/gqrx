/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Gqrx contributors.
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
#include <algorithm>
#include <chrono>

#include <gnuradio/io_signature.h>

#include "dsp/iq_bridge.h"

iq_ringbuffer::iq_ringbuffer(size_t capacity)
    : d_buf(capacity),
      d_capacity(capacity),
      d_head(0),
      d_tail(0),
      d_count(0),
      d_stopped(false)
{
}

void iq_ringbuffer::push(const gr_complex *in, size_t n)
{
    if (n == 0 || d_capacity == 0)
        return;

    {
        std::lock_guard<std::mutex> lock(d_mutex);

        if (n >= d_capacity)
        {
            in += (n - d_capacity);
            n = d_capacity;
            d_head = 0;
            d_tail = 0;
            d_count = 0;
        }
        else if (d_count + n > d_capacity)
        {
            size_t drop = d_count + n - d_capacity;
            d_tail = (d_tail + drop) % d_capacity;
            d_count -= drop;
        }

        size_t first = std::min(n, d_capacity - d_head);
        std::copy(in, in + first, d_buf.begin() + d_head);
        if (n > first)
            std::copy(in + first, in + n, d_buf.begin());

        d_head = (d_head + n) % d_capacity;
        d_count += n;
    }

    d_data_cv.notify_one();
}

size_t iq_ringbuffer::pop(gr_complex *out, size_t max_n)
{
    if (max_n == 0 || d_capacity == 0)
        return 0;

    std::unique_lock<std::mutex> lock(d_mutex);
    d_data_cv.wait_for(lock, std::chrono::milliseconds(10), [this]() {
        return d_count > 0 || d_stopped;
    });

    if (d_stopped && d_count == 0)
        return 0;

    size_t to_read = std::min(max_n, d_count);
    if (to_read == 0)
        return 0;

    size_t first = std::min(to_read, d_capacity - d_tail);
    std::copy(d_buf.begin() + d_tail, d_buf.begin() + d_tail + first, out);
    if (to_read > first)
        std::copy(d_buf.begin(), d_buf.begin() + (to_read - first), out + first);

    d_tail = (d_tail + to_read) % d_capacity;
    d_count -= to_read;

    return to_read;
}

void iq_ringbuffer::clear()
{
    std::lock_guard<std::mutex> lock(d_mutex);
    d_head = 0;
    d_tail = 0;
    d_count = 0;
}

void iq_ringbuffer::set_stopped(bool stopped)
{
    {
        std::lock_guard<std::mutex> lock(d_mutex);
        d_stopped = stopped;
    }
    d_data_cv.notify_all();
}

iq_bridge_sink_sptr make_iq_bridge_sink(const iq_ringbuffer_sptr &ring)
{
    return gnuradio::get_initial_sptr(new iq_bridge_sink(ring));
}

iq_bridge_sink::iq_bridge_sink(const iq_ringbuffer_sptr &ring)
    : gr::sync_block("iq_bridge_sink",
                     gr::io_signature::make(1, 1, sizeof(gr_complex)),
                     gr::io_signature::make(0, 0, 0)),
      d_ring(ring)
{
}

int iq_bridge_sink::work(int noutput_items,
                         gr_vector_const_void_star &input_items,
                         gr_vector_void_star &output_items)
{
    (void)output_items;
    const gr_complex *in = static_cast<const gr_complex *>(input_items[0]);
    d_ring->push(in, static_cast<size_t>(noutput_items));
    return noutput_items;
}

iq_bridge_src_sptr make_iq_bridge_src(const iq_ringbuffer_sptr &ring)
{
    return gnuradio::get_initial_sptr(new iq_bridge_src(ring));
}

iq_bridge_src::iq_bridge_src(const iq_ringbuffer_sptr &ring)
    : gr::sync_block("iq_bridge_src",
                     gr::io_signature::make(0, 0, 0),
                     gr::io_signature::make(1, 1, sizeof(gr_complex))),
      d_ring(ring)
{
}

bool iq_bridge_src::start()
{
    d_ring->set_stopped(false);
    return gr::sync_block::start();
}

bool iq_bridge_src::stop()
{
    d_ring->set_stopped(true);
    return gr::sync_block::stop();
}

int iq_bridge_src::work(int noutput_items,
                        gr_vector_const_void_star &input_items,
                        gr_vector_void_star &output_items)
{
    (void)input_items;
    gr_complex *out = static_cast<gr_complex *>(output_items[0]);
    size_t read = d_ring->pop(out, static_cast<size_t>(noutput_items));
    return static_cast<int>(read);
}
