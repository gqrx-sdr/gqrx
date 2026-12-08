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
#ifndef IQ_BRIDGE_H
#define IQ_BRIDGE_H

#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

#include <gnuradio/sync_block.h>

class iq_ringbuffer
{
public:
    static const size_t DEFAULT_CAPACITY = 4 * 1024 * 1024;

    explicit iq_ringbuffer(size_t capacity = DEFAULT_CAPACITY);

    void push(const gr_complex *in, size_t n);
    size_t pop(gr_complex *out, size_t max_n);
    void clear();
    void set_stopped(bool stopped);

private:
    std::vector<gr_complex> d_buf;
    size_t d_capacity;
    size_t d_head;
    size_t d_tail;
    size_t d_count;
    bool d_stopped;
    std::mutex d_mutex;
    std::condition_variable d_data_cv;
};

typedef std::shared_ptr<iq_ringbuffer> iq_ringbuffer_sptr;

class iq_bridge_sink;
class iq_bridge_src;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<iq_bridge_sink> iq_bridge_sink_sptr;
typedef boost::shared_ptr<iq_bridge_src> iq_bridge_src_sptr;
#else
typedef std::shared_ptr<iq_bridge_sink> iq_bridge_sink_sptr;
typedef std::shared_ptr<iq_bridge_src> iq_bridge_src_sptr;
#endif

iq_bridge_sink_sptr make_iq_bridge_sink(const iq_ringbuffer_sptr &ring);
iq_bridge_src_sptr make_iq_bridge_src(const iq_ringbuffer_sptr &ring);

class iq_bridge_sink : public gr::sync_block
{
    friend iq_bridge_sink_sptr make_iq_bridge_sink(const iq_ringbuffer_sptr &ring);

protected:
    explicit iq_bridge_sink(const iq_ringbuffer_sptr &ring);

public:
    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    iq_ringbuffer_sptr d_ring;
};

class iq_bridge_src : public gr::sync_block
{
    friend iq_bridge_src_sptr make_iq_bridge_src(const iq_ringbuffer_sptr &ring);

protected:
    explicit iq_bridge_src(const iq_ringbuffer_sptr &ring);

public:
    bool start() override;
    bool stop() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    iq_ringbuffer_sptr d_ring;
};

#endif /* IQ_BRIDGE_H */
