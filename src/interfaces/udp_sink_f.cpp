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
#include <gnuradio/io_signature.h>

#include <cstddef>
#include <iostream>
#include <string>

#include "udp_sink_f.h"


/*
 * Create a new instance of udp_sink_f and return an
 * upcasted shared_ptr. This is effectively the public
 * constructor.
 */
udp_sink_f_sptr make_udp_sink_f()
{
    return gnuradio::get_initial_sptr(new udp_sink_f());
}

static const int MIN_IN = 2;  /*!< Minimum number of input streams. */
static const int MAX_IN = 2;  /*!< Maximum number of input streams. */
static const int MIN_OUT = 0; /*!< Minimum number of output streams. */
static const int MAX_OUT = 0; /*!< Maximum number of output streams. */

// nc is used widely for receiving UDP streams and some versions of nc,
// notably on MacOS, use a 1024 byte buffer so we need to make sure we
// don't send packets that are larger than that, otherwise data will be
// lost.
static const std::size_t PAYLOAD_SIZE = 1024;
static const std::size_t PAYLOAD_SAMPLES = PAYLOAD_SIZE / sizeof(int16_t);

static inline int16_t float_to_s16(float sample)
{
    float scaled = sample * 32767.0f;
    if (scaled > 32767.0f)
        return 32767;
    if (scaled < -32768.0f)
        return -32768;
    return static_cast<int16_t>(scaled);
}

udp_sink_f::udp_sink_f()
    : gr::sync_block("udp_sink_f",
                     gr::io_signature::make(MIN_IN, MAX_IN, sizeof(float)),
                     gr::io_signature::make(MIN_OUT, MAX_OUT, sizeof(float))),
      d_streaming(false),
      d_stereo(false)
{
    d_buf.reserve(PAYLOAD_SAMPLES);
}

udp_sink_f::~udp_sink_f()
{
    stop_streaming();
}

/*! \brief Start streaming through the UDP sink
 *  \param host The hostname or IP address of the client.
 *  \param port The port used for the UDP stream
 *  \param stereo Select mono or stereo streaming
 */
void udp_sink_f::start_streaming(const std::string host, int port, bool stereo)
{
    std::lock_guard<std::mutex> lock(d_mutex);

    d_streaming = false;
    if (d_socket)
    {
        boost::system::error_code ec;
        d_socket->close(ec);
        d_socket.reset();
    }
    d_buf.clear();

    try
    {
        boost::asio::ip::udp::resolver resolver(d_io_context);
#if BOOST_VERSION >= 106600
        auto results = resolver.resolve(host, std::to_string(port));
        d_endpoint = *results.begin();
#else
        boost::asio::ip::udp::resolver::query query(host, std::to_string(port));
        d_endpoint = *resolver.resolve(query);
#endif
        d_socket.reset(new boost::asio::ip::udp::socket(d_io_context));
        d_socket->open(d_endpoint.protocol());
        d_stereo = stereo;
        d_streaming = true;

        std::cout << "Starting UDP streaming, Host: " << host;
        std::cout << ", Port: " << std::to_string(port) << ", ";
        std::cout << (stereo ? "Stereo" : "Mono") << std::endl;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Error starting UDP streaming to " << host << ":" << port
                  << ": " << e.what() << std::endl;
        d_socket.reset();
        d_streaming = false;
    }
}


void udp_sink_f::stop_streaming(void)
{
    std::lock_guard<std::mutex> lock(d_mutex);

    if (!d_streaming && !d_socket)
        return;

    d_streaming = false;
    d_buf.clear();

    if (d_socket)
    {
        boost::system::error_code ec;
        d_socket->close(ec);
        d_socket.reset();
    }

    std::cout << "Disconnected UDP streaming" << std::endl;
}

int udp_sink_f::work(int noutput_items,
                     gr_vector_const_void_star &input_items,
                     gr_vector_void_star &output_items)
{
    (void)output_items;

    std::lock_guard<std::mutex> lock(d_mutex);
    if (!d_streaming || !d_socket)
        return noutput_items;

    const float *in0 = static_cast<const float *>(input_items[0]);
    const float *in1 = static_cast<const float *>(input_items[1]);
    boost::system::error_code ec;

    for (int i = 0; i < noutput_items; ++i)
    {
        d_buf.push_back(float_to_s16(in0[i]));
        if (d_buf.size() == PAYLOAD_SAMPLES)
        {
            d_socket->send_to(boost::asio::buffer(d_buf.data(), d_buf.size() * sizeof(int16_t)),
                              d_endpoint, 0, ec);
            d_buf.clear();
        }

        if (d_stereo)
        {
            d_buf.push_back(float_to_s16(in1[i]));
            if (d_buf.size() == PAYLOAD_SAMPLES)
            {
                d_socket->send_to(boost::asio::buffer(d_buf.data(), d_buf.size() * sizeof(int16_t)),
                                  d_endpoint, 0, ec);
                d_buf.clear();
            }
        }
    }

    return noutput_items;
}
