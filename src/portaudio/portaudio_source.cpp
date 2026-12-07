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
#include <gnuradio/io_signature.h>
#include <stdio.h>

#include "device_list.h"
#include "portaudio_source.h"

portaudio_source_sptr make_portaudio_source(const string device_name,
                                            int audio_rate,
                                            const string app_name,
                                            const string stream_name)
{
    return gnuradio::get_initial_sptr(new portaudio_source(device_name,
                                                           audio_rate,
                                                           app_name,
                                                           stream_name));
}

portaudio_source::portaudio_source(const string device_name, int audio_rate,
                                   const string app_name, const string stream_name)
  : gr::sync_block("portaudio_source",
        gr::io_signature::make(0, 0, 0),
        gr::io_signature::make(1, 1, sizeof(float))),
    d_stream(nullptr),
    d_stream_name(stream_name),
    d_app_name(app_name),
    d_audio_rate(audio_rate),
    d_valid_device(false)
{
    select_device(device_name);
}

portaudio_source::~portaudio_source()
{
    stop();
}

void portaudio_source::select_device(string device_name)
{
    portaudio_device_list devices;
    PaDeviceIndex idx = devices.get_input_device_index(device_name);
    if (idx == -1)
        idx = Pa_GetDefaultInputDevice();

    if (idx == paNoDevice || idx < 0)
    {
        d_valid_device = false;
        return;
    }

    const PaDeviceInfo *info = Pa_GetDeviceInfo(idx);
    if (!info || info->maxInputChannels < 1)
    {
        d_valid_device = false;
        return;
    }

    d_in_params.device = idx;
    d_in_params.channelCount = 1;
    d_in_params.sampleFormat = paFloat32;
    d_in_params.suggestedLatency = info->defaultLowInputLatency;
    d_in_params.hostApiSpecificStreamInfo = NULL;
    d_valid_device = true;
}

bool portaudio_source::start()
{
    if (!d_valid_device)
        return true;

    PaError err = Pa_OpenStream(&d_stream,
                                &d_in_params,
                                NULL,
                                d_audio_rate,
                                512,
                                paClipOff,
                                NULL,
                                NULL);
    if (err != paNoError)
    {
        fprintf(stderr, "portaudio_source::start(): Failed to open stream: %s\n", Pa_GetErrorText(err));
        d_stream = nullptr;
        return true;
    }

    err = Pa_StartStream(d_stream);
    if (err != paNoError)
    {
        fprintf(stderr, "portaudio_source::start(): Failed to start stream: %s\n", Pa_GetErrorText(err));
        Pa_CloseStream(d_stream);
        d_stream = nullptr;
    }
    return true;
}

bool portaudio_source::stop()
{
    if (d_stream)
    {
        Pa_StopStream(d_stream);
        Pa_CloseStream(d_stream);
        d_stream = nullptr;
    }
    return true;
}

int portaudio_source::work(int noutput_items,
                           gr_vector_const_void_star &input_items,
                           gr_vector_void_star &output_items)
{
    (void)input_items;
    float *out = static_cast<float *>(output_items[0]);

    if (!d_stream)
    {
        std::fill(out, out + noutput_items, 0.0f);
        return noutput_items;
    }

    PaError err = Pa_ReadStream(d_stream, out, static_cast<unsigned long>(noutput_items));
    if (err != paNoError && err != paInputOverflowed)
    {
        std::fill(out, out + noutput_items, 0.0f);
    }
    return noutput_items;
}
