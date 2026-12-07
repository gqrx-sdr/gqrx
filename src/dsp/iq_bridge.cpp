/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Md. Fazlul Karim.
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
#include <utility>

#include <gnuradio/io_signature.h>

#include "dsp/iq_bridge.h"

iq_bridge_fifo::iq_bridge_fifo(size_t capacity)
    : d_buf(std::max<size_t>(1, capacity), gr_complex(0.0f, 0.0f)),
      d_cap(d_buf.size()),
      d_head(0),
      d_size(0),
      d_abort(false),
      d_dropped(0)
{
}

void iq_bridge_fifo::push(const gr_complex *data, size_t count)
{
    if (!data || count == 0)
        return;

    {
        std::lock_guard<std::mutex> lock(d_mutex);

        if (count >= d_cap)
        {
            const size_t skip = count - d_cap;
            d_dropped += static_cast<uint64_t>(d_size + skip);
            std::copy_n(data + skip, d_cap, d_buf.data());
            d_head = 0;
            d_size = d_cap;
        }
        else
        {
            if (d_size + count > d_cap)
            {
                const size_t drop = (d_size + count) - d_cap;
                d_head = (d_head + drop) % d_cap;
                d_size -= drop;
                d_dropped += static_cast<uint64_t>(drop);
            }

            const size_t tail = (d_head + d_size) % d_cap;
            const size_t first = std::min(count, d_cap - tail);
            std::copy_n(data, first, d_buf.data() + tail);
            if (count > first)
                std::copy_n(data + first, count - first, d_buf.data());
            d_size += count;
        }
    }

    d_cv.notify_one();
}

size_t iq_bridge_fifo::pop(gr_complex *out, size_t max_count, std::chrono::milliseconds timeout)
{
    if (!out || max_count == 0)
        return 0;

    std::unique_lock<std::mutex> lock(d_mutex);
    if (!d_cv.wait_for(lock, timeout, [this]() { return d_size > 0 || d_abort; }))
        return 0;

    if (d_abort || d_size == 0)
        return 0;

    const size_t n = std::min(max_count, d_size);
    const size_t first = std::min(n, d_cap - d_head);
    std::copy_n(d_buf.data() + d_head, first, out);
    if (n > first)
        std::copy_n(d_buf.data(), n - first, out + first);

    d_head = (d_head + n) % d_cap;
    d_size -= n;
    return n;
}

void iq_bridge_fifo::set_abort(bool abort)
{
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(d_mutex);
        d_abort = abort;
        notify = abort;
    }
    if (notify)
        d_cv.notify_all();
}

void iq_bridge_fifo::clear()
{
    std::lock_guard<std::mutex> lock(d_mutex);
    d_head = 0;
    d_size = 0;
}

void iq_bridge_fifo::reset()
{
    std::lock_guard<std::mutex> lock(d_mutex);
    d_head = 0;
    d_size = 0;
    d_abort = false;
}

void iq_bridge_fifo::set_capacity(size_t new_cap)
{
    new_cap = std::max<size_t>(1, new_cap);
    std::lock_guard<std::mutex> lock(d_mutex);
    if (new_cap == d_cap)
        return;

    d_buf.assign(new_cap, gr_complex(0.0f, 0.0f));
    d_cap = new_cap;
    d_head = 0;
    d_size = 0;
}

size_t iq_bridge_fifo::size() const
{
    std::lock_guard<std::mutex> lock(d_mutex);
    return d_size;
}

size_t iq_bridge_fifo::capacity() const
{
    std::lock_guard<std::mutex> lock(d_mutex);
    return d_cap;
}

uint64_t iq_bridge_fifo::dropped() const
{
    std::lock_guard<std::mutex> lock(d_mutex);
    return d_dropped;
}

iq_bridge_sink_c_sptr make_iq_bridge_sink_c(std::shared_ptr<iq_bridge_fifo> fifo)
{
    return gnuradio::get_initial_sptr(new iq_bridge_sink_c(std::move(fifo)));
}

iq_bridge_source_c_sptr make_iq_bridge_source_c(
    std::shared_ptr<iq_bridge_fifo> fifo,
    std::chrono::milliseconds timeout)
{
    return gnuradio::get_initial_sptr(new iq_bridge_source_c(std::move(fifo), timeout));
}

iq_bridge_sink_c::iq_bridge_sink_c(std::shared_ptr<iq_bridge_fifo> fifo)
    : gr::sync_block("iq_bridge_sink_c",
                     gr::io_signature::make(1, 1, sizeof(gr_complex)),
                     gr::io_signature::make(0, 0, 0)),
      d_fifo(std::move(fifo))
{
}

int iq_bridge_sink_c::work(int noutput_items,
                           gr_vector_const_void_star &input_items,
                           gr_vector_void_star &output_items)
{
    (void)output_items;

    if (noutput_items <= 0)
        return 0;

    if (d_fifo)
    {
        const auto *in = static_cast<const gr_complex *>(input_items[0]);
        d_fifo->push(in, static_cast<size_t>(noutput_items));
    }

    return noutput_items;
}

iq_bridge_source_c::iq_bridge_source_c(std::shared_ptr<iq_bridge_fifo> fifo,
                                       std::chrono::milliseconds timeout)
    : gr::sync_block("iq_bridge_source_c",
                     gr::io_signature::make(0, 0, 0),
                     gr::io_signature::make(1, 1, sizeof(gr_complex))),
      d_fifo(std::move(fifo)),
      d_timeout(timeout)
{
}

int iq_bridge_source_c::work(int noutput_items,
                             gr_vector_const_void_star &input_items,
                             gr_vector_void_star &output_items)
{
    (void)input_items;

    if (noutput_items <= 0 || !d_fifo)
        return 0;

    auto *out = static_cast<gr_complex *>(output_items[0]);
    const size_t got = d_fifo->pop(out, static_cast<size_t>(noutput_items), d_timeout);
    return static_cast<int>(got);
}
