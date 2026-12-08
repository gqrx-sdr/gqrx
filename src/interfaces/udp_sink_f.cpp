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
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET socket_t;
#define CLOSE_SOCKET closesocket
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
typedef int socket_t;
#define INVALID_SOCKET (-1)
#define CLOSE_SOCKET ::close
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <gnuradio/io_signature.h>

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

static const int NUM_IN = 2;  /*!< Number of input streams. */

// nc is used widely for receiving UDP streams and some versions of nc,
// notably on MacOS, use a 1024 byte buffer so we need to make sure we
// don't send packets that are larger than that, otherwise data will be
// lost.
static const int PAYLOAD_SIZE = 1024;
static const size_t PACKET_SAMPLES = PAYLOAD_SIZE / sizeof(int16_t);

static const intptr_t NO_SOCKET = -1;

static int16_t to_short(float x)
{
    x = std::max(-1.0f, std::min(1.0f, x));
    return (int16_t) std::lrint(x * 32767.0f);
}

udp_sink_f::udp_sink_f()
    : gr::sync_block("udp_sink_f",
                     gr::io_signature::make(NUM_IN, NUM_IN, sizeof(float)),
                     gr::io_signature::make(0, 0, 0)),
      d_socket(NO_SOCKET),
      d_stereo(false)
{
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    d_packet.reserve(PACKET_SAMPLES);
}

udp_sink_f::~udp_sink_f()
{
    {
        std::lock_guard<std::mutex> lock(d_mutex);
        close_socket_locked();
    }
#ifdef _WIN32
    WSACleanup();
#endif
}

void udp_sink_f::close_socket_locked()
{
    if (d_socket != NO_SOCKET)
        CLOSE_SOCKET((socket_t) d_socket);
    d_socket = NO_SOCKET;
    d_addr.clear();
    d_packet.clear();
}

/*! \brief Start streaming through the UDP sink
 *  \param host The hostname or IP address of the client.
 *  \param port The port used for the UDP stream
 *  \param stereo Select mono or stereo streaming
 */
void udp_sink_f::start_streaming(const std::string host, int port, bool stereo)
{
    std::cout << "Starting UDP streaming, Host: " << host;
    std::cout << ", Port: " << std::to_string(port) << ", ";
    std::cout << (stereo ? "Stereo" : "Mono") << std::endl;

    // Resolve the host here, in the caller's thread, not in work().
    // Prefer IPv4 like the previous GNU Radio sink did: "localhost" often
    // resolves to ::1 first, while UDP listeners such as "nc -u -l" usually
    // listen on IPv4 only.
    struct addrinfo hints;
    struct addrinfo *res = nullptr;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;

    const std::string service = std::to_string(port);
    int err = getaddrinfo(host.c_str(), service.c_str(), &hints, &res);
    if (err != 0 || res == nullptr)
    {
        // IPv6-only host
        hints.ai_family = AF_UNSPEC;
        err = getaddrinfo(host.c_str(), service.c_str(), &hints, &res);
    }
    if (err != 0 || res == nullptr)
    {
        std::cout << "UDP streaming: can not resolve " << host << std::endl;
        return;
    }

    socket_t sock = INVALID_SOCKET;
    struct addrinfo *ai;
    for (ai = res; ai != nullptr; ai = ai->ai_next)
    {
        sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock != INVALID_SOCKET)
            break;
    }

    if (sock == INVALID_SOCKET)
    {
        std::cout << "UDP streaming: can not create socket" << std::endl;
        freeaddrinfo(res);
        return;
    }

    std::vector<uint8_t> addr((const uint8_t *) ai->ai_addr,
                              (const uint8_t *) ai->ai_addr + ai->ai_addrlen);
    freeaddrinfo(res);

    std::lock_guard<std::mutex> lock(d_mutex);
    close_socket_locked();
    d_socket = (intptr_t) sock;
    d_addr = addr;
    d_stereo = stereo;
}


void udp_sink_f::stop_streaming(void)
{
    {
        std::lock_guard<std::mutex> lock(d_mutex);
        close_socket_locked();
    }

    std::cout << "Disconnected UDP streaming" << std::endl;
}

int udp_sink_f::work(int noutput_items,
                     gr_vector_const_void_star &input_items,
                     gr_vector_void_star &output_items)
{
    (void) output_items;

    std::lock_guard<std::mutex> lock(d_mutex);

    if (d_socket == NO_SOCKET)
        return noutput_items;   // not streaming: drop samples

    const float *left  = static_cast<const float *>(input_items[0]);
    const float *right = static_cast<const float *>(input_items[1]);

    for (int i = 0; i < noutput_items; i++)
    {
        d_packet.push_back(to_short(left[i]));
        if (d_stereo)
            d_packet.push_back(to_short(right[i]));

        if (d_packet.size() >= PACKET_SAMPLES)
        {
            // UDP is best effort, so send errors are ignored
            sendto((socket_t) d_socket,
                   reinterpret_cast<const char *>(d_packet.data()),
                   (int) (d_packet.size() * sizeof(int16_t)), 0,
                   reinterpret_cast<const struct sockaddr *>(d_addr.data()),
                   (socklen_t) d_addr.size());
            d_packet.clear();
        }
    }

    return noutput_items;
}
