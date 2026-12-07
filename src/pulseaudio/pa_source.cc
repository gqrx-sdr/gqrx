/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2012 Alexandru Csete OZ9AEC.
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

#include <pulse/simple.h>
#include <pulse/error.h>
#include <pulse/gccmacro.h>

#include "pa_source.h"


#define SAMPLES_PER_BUFFER 1024 /*! Max number of samples we read every cycle. */


/*! \brief Create a new pulseaudio source object.
 *  \param device_name The name of the audio device, or empty for default.
 *  \param sample_rate The sample rate of the audio stream.
 *  \param num_chan The number of channels (1 for mono, 2 for stereo).
 *  \param app_name Application name.
 *  \param stream_name The audio stream name.
 */
pa_source_sptr make_pa_source(const string device_name, int sample_rate, int num_chan,
                              const string app_name, const string stream_name)
{
    return gnuradio::get_initial_sptr(new pa_source(device_name, sample_rate, num_chan, app_name, stream_name));
}


pa_source::pa_source(const string device_name, int sample_rate, int num_chan,
                     const string app_name, const string stream_name)
  : gr::sync_block("pa_source",
        gr::io_signature::make(0, 0, 0),
        gr::io_signature::make(0, 0, 0)),
    d_stream_name(stream_name),
    d_app_name(app_name),
    d_pasrc(nullptr)
{
    int error = 0;

    if ((num_chan != 1) && (num_chan != 2))
        num_chan = 1;

    set_output_signature(gr::io_signature::make(1, num_chan, sizeof(float)));

    d_ss.format = PA_SAMPLE_FLOAT32LE;
    d_ss.rate = sample_rate;
    d_ss.channels = static_cast<uint8_t>(num_chan);

    pa_buffer_attr buf_attr;
    buf_attr.maxlength = static_cast<uint32_t>(-1);
    buf_attr.tlength = static_cast<uint32_t>(-1);
    buf_attr.prebuf = static_cast<uint32_t>(-1);
    buf_attr.minreq = static_cast<uint32_t>(-1);
    buf_attr.fragsize = static_cast<uint32_t>(SAMPLES_PER_BUFFER * num_chan * sizeof(float));

    d_pasrc = pa_simple_new(NULL,
                            d_app_name.c_str(),
                            PA_STREAM_RECORD,
                            device_name.empty() ? NULL : device_name.c_str(),
                            d_stream_name.c_str(),
                            &d_ss,
                            NULL,
                            &buf_attr,
                            &error);

    if (!d_pasrc)
    {
        fprintf(stderr, __FILE__ ": pa_simple_new() failed: %s\n", pa_strerror(error));
    }
}


pa_source::~pa_source()
{
    if (d_pasrc)
    {
        pa_simple_free(d_pasrc);
        d_pasrc = nullptr;
    }
}


void pa_source::select_device(string device_name)
{
    int error = 0;

    if (d_pasrc)
    {
        pa_simple_free(d_pasrc);
        d_pasrc = nullptr;
    }

    pa_buffer_attr buf_attr;
    buf_attr.maxlength = static_cast<uint32_t>(-1);
    buf_attr.tlength = static_cast<uint32_t>(-1);
    buf_attr.prebuf = static_cast<uint32_t>(-1);
    buf_attr.minreq = static_cast<uint32_t>(-1);
    buf_attr.fragsize = static_cast<uint32_t>(SAMPLES_PER_BUFFER * d_ss.channels * sizeof(float));

    d_pasrc = pa_simple_new(NULL,
                            d_app_name.c_str(),
                            PA_STREAM_RECORD,
                            device_name.empty() ? NULL : device_name.c_str(),
                            d_stream_name.c_str(),
                            &d_ss,
                            NULL,
                            &buf_attr,
                            &error);

    if (!d_pasrc)
    {
        fprintf(stderr, __FILE__ ": pa_simple_new() failed: %s\n", pa_strerror(error));
    }
}

int pa_source::work(int noutput_items,
                    gr_vector_const_void_star &input_items,
                    gr_vector_void_star &output_items)
{
    (void)input_items;

    int n = std::min<int>(noutput_items, SAMPLES_PER_BUFFER);
    if (n <= 0)
        return 0;

    float *out0 = static_cast<float *>(output_items[0]);
    float *out1 = (output_items.size() > 1) ? static_cast<float *>(output_items[1]) : nullptr;

    if (!d_pasrc)
    {
        std::fill(out0, out0 + n, 0.0f);
        if (out1)
            std::fill(out1, out1 + n, 0.0f);
        return n;
    }

    int error = 0;
    if (d_ss.channels == 1)
    {
        if (pa_simple_read(d_pasrc, out0, static_cast<size_t>(n) * sizeof(float), &error) < 0)
        {
            fprintf(stderr, __FILE__ ": pa_simple_read() failed: %s\n", pa_strerror(error));
            std::fill(out0, out0 + n, 0.0f);
        }
        return n;
    }

    float audio_buffer[SAMPLES_PER_BUFFER * 2];
    if (pa_simple_read(d_pasrc, &audio_buffer[0], static_cast<size_t>(n) * 2 * sizeof(float), &error) < 0)
    {
        fprintf(stderr, __FILE__ ": pa_simple_read() failed: %s\n", pa_strerror(error));
        std::fill(out0, out0 + n, 0.0f);
        if (out1)
            std::fill(out1, out1 + n, 0.0f);
        return n;
    }

    for (int i = 0; i < n; i++)
    {
        out0[i] = audio_buffer[i * 2];
        if (out1)
            out1[i] = audio_buffer[(i * 2) + 1];
    }

    return n;
}
