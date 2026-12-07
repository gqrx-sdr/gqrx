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
#ifndef IQ_BRIDGE_H
#define IQ_BRIDGE_H

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include <gnuradio/gr_complex.h>
#include <gnuradio/sync_block.h>

class iq_bridge_fifo;
class iq_bridge_sink_c;
class iq_bridge_source_c;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<iq_bridge_sink_c> iq_bridge_sink_c_sptr;
typedef boost::shared_ptr<iq_bridge_source_c> iq_bridge_source_c_sptr;
#else
typedef std::shared_ptr<iq_bridge_sink_c> iq_bridge_sink_c_sptr;
typedef std::shared_ptr<iq_bridge_source_c> iq_bridge_source_c_sptr;
#endif

/*! \brief Bounded thread-safe ring buffer bridging source and DSP flow graphs.
 *  \ingroup DSP
 *
 * The producer (push) never blocks so the hardware source thread never stalls
 * while the downstream DSP flow graph is locked or stopped; if the buffer
 * fills, the oldest samples are discarded.
 */
class iq_bridge_fifo
{
public:
    explicit iq_bridge_fifo(size_t capacity);

    void     push(const gr_complex *data, size_t count);
    size_t   pop(gr_complex *out, size_t max_count, std::chrono::milliseconds timeout);

    void     set_abort(bool abort);
    void     clear();
    void     reset();
    void     set_capacity(size_t new_cap);

    size_t   size() const;
    size_t   capacity() const;
    uint64_t dropped() const;

private:
    mutable std::mutex      d_mutex;
    std::condition_variable d_cv;
    std::vector<gr_complex> d_buf;
    size_t                  d_cap;
    size_t                  d_head;
    size_t                  d_size;
    bool                    d_abort;
    uint64_t                d_dropped;
};

/*! \brief Return a shared_ptr to a new iq_bridge_sink_c. */
iq_bridge_sink_c_sptr make_iq_bridge_sink_c(std::shared_ptr<iq_bridge_fifo> fifo);

/*! \brief Return a shared_ptr to a new iq_bridge_source_c. */
iq_bridge_source_c_sptr make_iq_bridge_source_c(
    std::shared_ptr<iq_bridge_fifo> fifo,
    std::chrono::milliseconds timeout = std::chrono::milliseconds(20));

/*! \brief Sink block writing complex baseband samples into iq_bridge_fifo.
 *  \ingroup DSP
 */
class iq_bridge_sink_c : public gr::sync_block
{
    friend iq_bridge_sink_c_sptr make_iq_bridge_sink_c(std::shared_ptr<iq_bridge_fifo> fifo);

protected:
    explicit iq_bridge_sink_c(std::shared_ptr<iq_bridge_fifo> fifo);

public:
    ~iq_bridge_sink_c() override = default;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    std::shared_ptr<iq_bridge_fifo> d_fifo;
};

/*! \brief Source block reading complex baseband samples from iq_bridge_fifo.
 *  \ingroup DSP
 */
class iq_bridge_source_c : public gr::sync_block
{
    friend iq_bridge_source_c_sptr make_iq_bridge_source_c(
        std::shared_ptr<iq_bridge_fifo> fifo,
        std::chrono::milliseconds timeout);

protected:
    iq_bridge_source_c(std::shared_ptr<iq_bridge_fifo> fifo,
                       std::chrono::milliseconds timeout);

public:
    ~iq_bridge_source_c() override = default;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    std::shared_ptr<iq_bridge_fifo> d_fifo;
    std::chrono::milliseconds       d_timeout;
};

#endif // IQ_BRIDGE_H
