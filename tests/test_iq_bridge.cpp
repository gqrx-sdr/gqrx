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
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gnuradio/blocks/null_sink.h>
#include <gnuradio/hier_block2.h>
#include <gnuradio/io_signature.h>
#include <gnuradio/sync_block.h>
#include <gnuradio/top_block.h>

#include "dsp/iq_bridge.h"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            std::fprintf(stderr, "CHECK failed (%s:%d): %s\n",                 \
                         __FILE__, __LINE__, #cond);                           \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

bool wait_until(const std::function<bool()> &pred, int timeout_ms)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pred())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

class counting_source_c;
class counting_sink_c;
class rewiring_hier_sink_c;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<counting_source_c> counting_source_c_sptr;
typedef boost::shared_ptr<counting_sink_c> counting_sink_c_sptr;
typedef boost::shared_ptr<rewiring_hier_sink_c> rewiring_hier_sink_c_sptr;
#else
typedef std::shared_ptr<counting_source_c> counting_source_c_sptr;
typedef std::shared_ptr<counting_sink_c> counting_sink_c_sptr;
typedef std::shared_ptr<rewiring_hier_sink_c> rewiring_hier_sink_c_sptr;
#endif

// Simulates an osmosdr/SoapyRemote source that aborts if GNU Radio invokes
// stop() unexpectedly during active operation (block_executor::~block_executor
// calls stop() in a noexcept context).
class counting_source_c : public gr::sync_block
{
public:
    static counting_source_c_sptr make()
    {
        return gnuradio::get_initial_sptr(new counting_source_c());
    }

    bool start() override
    {
        d_starts.fetch_add(1);
        return gr::sync_block::start();
    }

    bool stop() override
    {
        d_stops.fetch_add(1);
        if (!d_allow_stop.load())
        {
            throw std::runtime_error(
                "SoapyRPCUnpacker::recv(header) FAIL: recv() [104: Connection reset by peer]");
        }
        return gr::sync_block::stop();
    }

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override
    {
        (void)input_items;
        if (d_stalled.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return 0;
        }

        const int count = std::min(noutput_items, 512);
        auto *out = static_cast<gr_complex *>(output_items[0]);
        for (int i = 0; i < count; ++i)
        {
            const uint64_t seq = d_seq++;
            const float val = static_cast<float>(seq);
            out[i] = gr_complex(val, -val);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return count;
    }

    void allow_stop(bool allow) { d_allow_stop.store(allow); }
    void set_stalled(bool stalled) { d_stalled.store(stalled); }
    int  start_count() const { return d_starts.load(); }
    int  stop_count() const { return d_stops.load(); }

private:
    counting_source_c()
        : gr::sync_block("counting_source_c",
                         gr::io_signature::make(0, 0, 0),
                         gr::io_signature::make(1, 1, sizeof(gr_complex))),
          d_starts(0),
          d_stops(0),
          d_allow_stop(false),
          d_stalled(false),
          d_seq(0)
    {
    }

    std::atomic<int>  d_starts;
    std::atomic<int>  d_stops;
    std::atomic<bool> d_allow_stop;
    std::atomic<bool> d_stalled;
    uint64_t          d_seq;
};

class counting_sink_c : public gr::sync_block
{
public:
    static counting_sink_c_sptr make()
    {
        return gnuradio::get_initial_sptr(new counting_sink_c());
    }

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override
    {
        (void)output_items;
        const auto *in = static_cast<const gr_complex *>(input_items[0]);
        if (noutput_items > 0)
        {
            for (int i = 0; i < noutput_items; ++i)
            {
                const float cur = in[i].real();
                const float prev = d_last_real;
                if (d_seen.load() > 0 && cur < prev)
                    d_non_monotonic.fetch_add(1);
                d_last_real = cur;
            }
            d_seen.fetch_add(static_cast<uint64_t>(noutput_items));
        }
        return noutput_items;
    }

    uint64_t seen() const { return d_seen.load(); }
    int      non_monotonic() const { return d_non_monotonic.load(); }

private:
    counting_sink_c()
        : gr::sync_block("counting_sink_c",
                         gr::io_signature::make(1, 1, sizeof(gr_complex)),
                         gr::io_signature::make(0, 0, 0)),
          d_seen(0),
          d_non_monotonic(0),
          d_last_real(0.0f)
    {
    }

    std::atomic<uint64_t> d_seen;
    std::atomic<int>      d_non_monotonic;
    float                 d_last_real;
};

// Reproduces udp_sink_f / wfmrx internal hier_block2::lock()/unlock() rewiring.
class rewiring_hier_sink_c : public gr::hier_block2
{
public:
    static rewiring_hier_sink_c_sptr make()
    {
        return gnuradio::get_initial_sptr(new rewiring_hier_sink_c());
    }

    void toggle()
    {
        lock();
        disconnect_all();
        d_use_alt = !d_use_alt;
        connect(self(), 0, d_use_alt ? d_null1 : d_null0, 0);
        unlock();
    }

private:
    rewiring_hier_sink_c()
        : gr::hier_block2("rewiring_hier_sink_c",
                          gr::io_signature::make(1, 1, sizeof(gr_complex)),
                          gr::io_signature::make(0, 0, 0)),
          d_null0(gr::blocks::null_sink::make(sizeof(gr_complex))),
          d_null1(gr::blocks::null_sink::make(sizeof(gr_complex))),
          d_use_alt(false)
    {
        connect(self(), 0, d_null0, 0);
    }

    gr::blocks::null_sink::sptr d_null0;
    gr::blocks::null_sink::sptr d_null1;
    bool                        d_use_alt;
};

void test_fifo_ordering_and_wrap()
{
    iq_bridge_fifo fifo(8);
    CHECK(fifo.capacity() == 8);
    CHECK(fifo.size() == 0);

    std::vector<gr_complex> in1(5);
    for (size_t i = 0; i < in1.size(); ++i)
        in1[i] = gr_complex(static_cast<float>(i + 1), static_cast<float>(i + 10));
    fifo.push(in1.data(), in1.size());
    CHECK(fifo.size() == 5);

    std::vector<gr_complex> out1(3);
    const size_t n1 = fifo.pop(out1.data(), out1.size(), std::chrono::milliseconds(50));
    CHECK(n1 == 3);
    CHECK(fifo.size() == 2);
    CHECK(out1[0] == gr_complex(1.0f, 10.0f));
    CHECK(out1[2] == gr_complex(3.0f, 12.0f));

    // Push 6 more samples so write wraps past end of ring (head=3, size=2 -> tail=5).
    std::vector<gr_complex> in2(6);
    for (size_t i = 0; i < in2.size(); ++i)
        in2[i] = gr_complex(static_cast<float>(i + 6), static_cast<float>(i + 15));
    fifo.push(in2.data(), in2.size());
    CHECK(fifo.size() == 8);
    CHECK(fifo.dropped() == 0);

    std::vector<gr_complex> out2(8);
    const size_t n2 = fifo.pop(out2.data(), out2.size(), std::chrono::milliseconds(50));
    CHECK(n2 == 8);
    CHECK(fifo.size() == 0);
    for (size_t i = 0; i < 8; ++i)
        CHECK(out2[i] == gr_complex(static_cast<float>(i + 4), static_cast<float>(i + 13)));
}

void test_fifo_overflow_and_resize()
{
    iq_bridge_fifo fifo(6);

    std::vector<gr_complex> bulk(10);
    for (size_t i = 0; i < bulk.size(); ++i)
        bulk[i] = gr_complex(static_cast<float>(i), 0.0f);

    // Oversized single push retains newest 6 samples.
    fifo.push(bulk.data(), bulk.size());
    CHECK(fifo.size() == 6);
    CHECK(fifo.dropped() == 4);

    std::vector<gr_complex> half(3);
    fifo.pop(half.data(), half.size(), std::chrono::milliseconds(50));
    CHECK(half[0].real() == 4.0f);
    CHECK(half[2].real() == 6.0f);

    // Overflow across existing tail drops oldest samples.
    std::vector<gr_complex> extra(5);
    for (size_t i = 0; i < extra.size(); ++i)
        extra[i] = gr_complex(static_cast<float>(100 + i), 0.0f);
    fifo.push(extra.data(), extra.size());
    CHECK(fifo.size() == 6);
    CHECK(fifo.dropped() == 6);

    std::vector<gr_complex> out(6);
    CHECK(fifo.pop(out.data(), out.size(), std::chrono::milliseconds(50)) == 6);
    CHECK(out[0].real() == 9.0f);
    CHECK(out[1].real() == 100.0f);
    CHECK(out[5].real() == 104.0f);

    // Same-capacity set_capacity preserves buffered samples; different capacity resets.
    fifo.push(half.data(), half.size());
    fifo.set_capacity(6);
    CHECK(fifo.size() == 3);
    fifo.set_capacity(16);
    CHECK(fifo.capacity() == 16);
    CHECK(fifo.size() == 0);
}

void test_fifo_timeout_and_abort()
{
    iq_bridge_fifo fifo(16);
    gr_complex sample(0.0f, 0.0f);

    CHECK(fifo.pop(&sample, 1, std::chrono::milliseconds(5)) == 0);

    std::thread aborter([&fifo]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        fifo.set_abort(true);
    });

    const auto t0 = std::chrono::steady_clock::now();
    const size_t n = fifo.pop(&sample, 1, std::chrono::milliseconds(2000));
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    aborter.join();

    CHECK(n == 0);
    CHECK(elapsed_ms < 500);

    fifo.reset();
    const gr_complex marker(42.0f, -42.0f);
    fifo.push(&marker, 1);
    CHECK(fifo.pop(&sample, 1, std::chrono::milliseconds(50)) == 1);
    CHECK(sample == marker);
}

void test_dual_top_block_isolation()
{
    auto fifo = std::make_shared<iq_bridge_fifo>(32768);
    auto source = counting_source_c::make();
    auto bridge_sink = make_iq_bridge_sink_c(fifo);
    auto bridge_src = make_iq_bridge_source_c(fifo, std::chrono::milliseconds(20));
    auto sink = counting_sink_c::make();
    auto rec_sink = gr::blocks::null_sink::make(sizeof(gr_complex));
    auto hier_sink = rewiring_hier_sink_c::make();

    gr::top_block_sptr src_tb = gr::make_top_block("test_src");
    gr::top_block_sptr dsp_tb = gr::make_top_block("test_dsp");

    src_tb->connect(source, 0, bridge_sink, 0);
    dsp_tb->connect(bridge_src, 0, sink, 0);
    dsp_tb->connect(bridge_src, 0, hier_sink, 0);

    dsp_tb->start();
    src_tb->start();

    CHECK(wait_until([&]() { return sink->seen() > 0; }, 2000));
    CHECK(source->start_count() == 1);
    CHECK(source->stop_count() == 0);

    for (int iter = 0; iter < 8; ++iter)
    {
        // 1. Simulate Rec / IQ rec / Sniffer lock() + unlock()
        const uint64_t before_rec = sink->seen();
        fifo->set_abort(true);
        dsp_tb->lock();
        fifo->set_abort(false);
        dsp_tb->connect(bridge_src, 0, rec_sink, 0);
        dsp_tb->unlock();
        CHECK(wait_until([&]() { return sink->seen() > before_rec; }, 2000));

        const uint64_t before_unrec = sink->seen();
        fifo->set_abort(true);
        dsp_tb->lock();
        fifo->set_abort(false);
        dsp_tb->disconnect(bridge_src, 0, rec_sink, 0);
        dsp_tb->unlock();
        CHECK(wait_until([&]() { return sink->seen() > before_unrec; }, 2000));

        // 2. Simulate UDP / wfmrx hier_block2::lock() + unlock()
        const uint64_t before_hier = sink->seen();
        hier_sink->toggle();
        CHECK(wait_until([&]() { return sink->seen() > before_hier; }, 2000));

        // 3. Simulate set_demod() / RDS full DSP stop/disconnect/reconnect/start
        const uint64_t before_demod = sink->seen();
        fifo->set_abort(true);
        dsp_tb->stop();
        dsp_tb->wait();
        dsp_tb->disconnect_all();
        dsp_tb->connect(bridge_src, 0, sink, 0);
        dsp_tb->connect(bridge_src, 0, hier_sink, 0);
        fifo->set_abort(false);
        dsp_tb->start();
        CHECK(wait_until([&]() { return sink->seen() > before_demod; }, 2000));

        // Hardware source must never have been stopped or restarted.
        CHECK(source->start_count() == 1);
        CHECK(source->stop_count() == 0);
    }

    // Simulate a stalled network source and verify DSP teardown does not hang.
    source->set_stalled(true);
    fifo->clear();
    const auto t_lock0 = std::chrono::steady_clock::now();
    fifo->set_abort(true);
    dsp_tb->lock();
    fifo->set_abort(false);
    dsp_tb->unlock();
    const auto lock_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t_lock0).count();
    CHECK(lock_ms < 500);

    const auto t_stop0 = std::chrono::steady_clock::now();
    fifo->set_abort(true);
    dsp_tb->stop();
    dsp_tb->wait();
    const auto stop_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t_stop0).count();
    CHECK(stop_ms < 500);
    CHECK(source->stop_count() == 0);

    // Explicit receiver stop shuts down the source top_block cleanly.
    source->allow_stop(true);
    source->set_stalled(false);
    src_tb->stop();
    src_tb->wait();

    CHECK(source->start_count() == 1);
    CHECK(source->stop_count() == 1);
    CHECK(sink->non_monotonic() == 0);
}

} // namespace

int main()
{
    test_fifo_ordering_and_wrap();
    test_fifo_overflow_and_resize();
    test_fifo_timeout_and_abort();
    test_dual_top_block_isolation();
    return g_failures == 0 ? 0 : 1;
}
