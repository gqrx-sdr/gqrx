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
#pragma once

#include <gnuradio/sync_block.h>
#include <portaudio.h>
#include <string>

using namespace std;

class portaudio_source;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<portaudio_source> portaudio_source_sptr;
#else
typedef std::shared_ptr<portaudio_source> portaudio_source_sptr;
#endif

portaudio_source_sptr make_portaudio_source(const string device_name,
                                            int audio_rate,
                                            const string app_name,
                                            const string stream_name);

/** Single-channel PortAudio capture source for transmitter audio input. */
class portaudio_source : public gr::sync_block
{
    friend portaudio_source_sptr make_portaudio_source(const string device_name,
                                                       int audio_rate,
                                                       const string app_name,
                                                       const string stream_name);

public:
    portaudio_source(const string device_name, int audio_rate,
                     const string app_name, const string stream_name);
    ~portaudio_source() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

    bool start() override;
    bool stop() override;

    void select_device(string device_name);

private:
    PaStream           *d_stream;
    PaStreamParameters  d_in_params;
    string              d_stream_name;
    string              d_app_name;
    int                 d_audio_rate;
    bool                d_valid_device;
};
