/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2013 Alexandru Csete OZ9AEC.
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

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>
#include <gnuradio/sync_block.h>


class udp_sink_f;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<udp_sink_f> udp_sink_f_sptr;
#else
typedef std::shared_ptr<udp_sink_f> udp_sink_f_sptr;
#endif

udp_sink_f_sptr make_udp_sink_f(void);

/*! \brief Stream audio as 16 bit samples over UDP.
 *
 * The block stays connected in the flow graph. start_streaming() and
 * stop_streaming() only open and close the network socket, so they can be
 * called while the flow graph is running without lock()/unlock() of the top
 * block, which would restart the signal source.
 * See https://github.com/gqrx-sdr/gqrx/issues/1445
 *
 * The data format is the same as before: native byte order 16 bit samples,
 * left channel only in mono mode and interleaved L/R in stereo mode, sent in
 * packets of at most PAYLOAD_SIZE bytes.
 */
class udp_sink_f : public gr::sync_block
{
public:
    udp_sink_f(void);
    ~udp_sink_f() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

    void start_streaming(const std::string host, int port, bool stereo);
    void stop_streaming(void);

private:
    void close_socket_locked(void);

    std::mutex            d_mutex;     /*!< Protects everything below. */
    intptr_t              d_socket;    /*!< Socket handle, -1 when not streaming. */
    std::vector<uint8_t>  d_addr;      /*!< Destination sockaddr. */
    bool                  d_stereo;
    std::vector<int16_t>  d_packet;    /*!< Samples waiting to be sent. */
};


#endif // UDP_SINK_F_H
