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
#include <gnuradio/io_signature.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "wav_sink_f.h"


wav_sink_f_sptr make_wav_sink_f()
{
    return gnuradio::get_initial_sptr(new wav_sink_f());
}

static const int MIN_IN = 2;
static const int MAX_IN = 2;
static const int MIN_OUT = 0;
static const int MAX_OUT = 0;
static const uint16_t WAV_CHANNELS = 2;
static const uint16_t WAV_BITS_PER_SAMPLE = 16;

static inline void write_u16_le(std::ostream &os, uint16_t v)
{
    char b[2];
    b[0] = static_cast<char>(v & 0xFF);
    b[1] = static_cast<char>((v >> 8) & 0xFF);
    os.write(b, 2);
}

static inline void write_u32_le(std::ostream &os, uint32_t v)
{
    char b[4];
    b[0] = static_cast<char>(v & 0xFF);
    b[1] = static_cast<char>((v >> 8) & 0xFF);
    b[2] = static_cast<char>((v >> 16) & 0xFF);
    b[3] = static_cast<char>((v >> 24) & 0xFF);
    os.write(b, 4);
}

static inline int16_t float_to_s16(float sample)
{
    float scaled = sample * 32767.0f;
    if (scaled > 32767.0f)
        return 32767;
    if (scaled < -32768.0f)
        return -32768;
    return static_cast<int16_t>(scaled);
}

wav_sink_f::wav_sink_f()
    : gr::sync_block("wav_sink_f",
                     gr::io_signature::make(MIN_IN, MAX_IN, sizeof(float)),
                     gr::io_signature::make(MIN_OUT, MAX_OUT, sizeof(float))),
      d_recording(false),
      d_gain(0.5f),
      d_data_bytes(0)
{
}

wav_sink_f::~wav_sink_f()
{
    stop_recording();
}

bool wav_sink_f::start_recording(const std::string &filename, unsigned int sample_rate, float gain)
{
    std::lock_guard<std::mutex> lock(d_mutex);

    if (d_recording)
        return false;

    d_file.open(filename, std::ios::binary | std::ios::trunc);
    if (!d_file.is_open())
        return false;

    uint32_t byte_rate = static_cast<uint32_t>(sample_rate) * WAV_CHANNELS * (WAV_BITS_PER_SAMPLE / 8);
    uint16_t block_align = WAV_CHANNELS * (WAV_BITS_PER_SAMPLE / 8);

    // 44-byte RIFF PCM WAV header placeholder
    d_file.write("RIFF", 4);
    write_u32_le(d_file, 36); // patched on close
    d_file.write("WAVE", 4);
    d_file.write("fmt ", 4);
    write_u32_le(d_file, 16); // PCM subchunk size
    write_u16_le(d_file, 1);  // PCM format
    write_u16_le(d_file, WAV_CHANNELS);
    write_u32_le(d_file, static_cast<uint32_t>(sample_rate));
    write_u32_le(d_file, byte_rate);
    write_u16_le(d_file, block_align);
    write_u16_le(d_file, WAV_BITS_PER_SAMPLE);
    d_file.write("data", 4);
    write_u32_le(d_file, 0); // patched on close

    if (!d_file.good())
    {
        d_file.close();
        return false;
    }

    d_gain = gain;
    d_data_bytes = 0;
    d_recording = true;

    return true;
}

void wav_sink_f::stop_recording(void)
{
    std::lock_guard<std::mutex> lock(d_mutex);

    if (!d_recording)
        return;

    if (d_file.is_open())
    {
        d_file.seekp(4, std::ios::beg);
        write_u32_le(d_file, 36 + d_data_bytes);
        d_file.seekp(40, std::ios::beg);
        write_u32_le(d_file, d_data_bytes);
        d_file.flush();
        d_file.close();
    }

    d_recording = false;
    d_data_bytes = 0;
}

int wav_sink_f::work(int noutput_items,
                     gr_vector_const_void_star &input_items,
                     gr_vector_void_star &output_items)
{
    (void)output_items;

    std::lock_guard<std::mutex> lock(d_mutex);
    if (!d_recording || !d_file.is_open())
        return noutput_items;

    const float *in0 = static_cast<const float *>(input_items[0]);
    const float *in1 = static_cast<const float *>(input_items[1]);

    std::size_t sample_count = static_cast<std::size_t>(noutput_items) * WAV_CHANNELS;
    if (d_buf.size() < sample_count)
        d_buf.resize(sample_count);

    for (int i = 0; i < noutput_items; ++i)
    {
        d_buf[static_cast<std::size_t>(i) * 2] = float_to_s16(in0[i] * d_gain);
        d_buf[static_cast<std::size_t>(i) * 2 + 1] = float_to_s16(in1[i] * d_gain);
    }

    std::streamsize bytes = static_cast<std::streamsize>(sample_count * sizeof(int16_t));
    d_file.write(reinterpret_cast<const char *>(d_buf.data()), bytes);
    if (d_file.good())
        d_data_bytes += static_cast<uint32_t>(bytes);

    return noutput_items;
}
