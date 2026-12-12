/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2013-2026 gqrx contributors.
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
#ifndef UDP_SINK_F_H
#define UDP_SINK_F_H

#include <gnuradio/sync_block.h>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

class udp_sink_f;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<udp_sink_f> udp_sink_f_sptr;
#else
typedef std::shared_ptr<udp_sink_f> udp_sink_f_sptr;
#endif

udp_sink_f_sptr make_udp_sink_f(void);

/*! \brief Audio UDP streaming sink.
 *  \ingroup INTERFACES
 *
 * A self-contained sync block that forwards the audio stream to a UDP
 * datagram socket. Unlike a hier_block2 with dynamic internal rewiring,
 * this block is connected once and toggles streaming in place, so no
 * internal blocks are created or destroyed for each streaming session.
 * This avoids the repeated graph rewiring (and source-stream interruptions
 * that come with it) for every streaming toggle.
 *
 * The stream is sent as raw interleaved 16-bit PCM (mono = 1 sample per
 * frame, stereo = L/R per frame), payload-size bounded like the previous
 * hier_block2 implementation.
 */
class udp_sink_f : public gr::sync_block
{
public:
    udp_sink_f(void);
    ~udp_sink_f() override;

    void start_streaming(const std::string host, int port, bool stereo);
    void stop_streaming();

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    /*! \brief Send any buffered samples as a single datagram. */
    void flush_buffer();

    std::mutex d_mutex;
    bool d_streaming;
    bool d_stereo;
    int d_sock;
    uint8_t d_sockaddr[128];
    size_t d_sockaddr_len;
    std::vector<int16_t> d_buffer;
};


#endif // UDP_SINK_F_H
