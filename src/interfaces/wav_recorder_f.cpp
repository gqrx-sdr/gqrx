/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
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
#include <cmath>
#include <iostream>
#include <gnuradio/io_signature.h>
#include "interfaces/wav_recorder_f.h"

static const int      NUM_CHANNELS = 2;
static const int      BYTES_PER_SAMPLE = 2;
static const uint32_t HEADER_SIZE = 44;
static const uint64_t MAX_DATA_BYTES = 0xFFFFFFFFull - HEADER_SIZE;

wav_recorder_f_sptr make_wav_recorder_f(unsigned int sample_rate, float gain)
{
    return gnuradio::get_initial_sptr(new wav_recorder_f(sample_rate, gain));
}

wav_recorder_f::wav_recorder_f(unsigned int sample_rate, float gain)
    : gr::sync_block("wav_recorder_f",
                     gr::io_signature::make(NUM_CHANNELS, NUM_CHANNELS, sizeof(float)),
                     gr::io_signature::make(0, 0, 0)),
      d_sample_rate(sample_rate),
      d_gain(gain),
      d_fp(nullptr),
      d_data_bytes(0)
{
}

wav_recorder_f::~wav_recorder_f()
{
    close();
}

/* Write little endian values independent of host byte order. */
static void put_u16(unsigned char *p, uint16_t v)
{
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
}

static void put_u32(unsigned char *p, uint32_t v)
{
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
    p[2] = (v >> 16) & 0xFF;
    p[3] = (v >> 24) & 0xFF;
}

void wav_recorder_f::write_header(uint32_t data_bytes)
{
    unsigned char h[HEADER_SIZE];
    const uint32_t block_align = NUM_CHANNELS * BYTES_PER_SAMPLE;

    std::copy_n("RIFF", 4, h);
    put_u32(h + 4, 36 + data_bytes);
    std::copy_n("WAVE", 4, h + 8);
    std::copy_n("fmt ", 4, h + 12);
    put_u32(h + 16, 16);                         // fmt chunk size
    put_u16(h + 20, 1);                          // PCM
    put_u16(h + 22, NUM_CHANNELS);
    put_u32(h + 24, d_sample_rate);
    put_u32(h + 28, d_sample_rate * block_align); // byte rate
    put_u16(h + 32, block_align);
    put_u16(h + 34, 8 * BYTES_PER_SAMPLE);       // bits per sample
    std::copy_n("data", 4, h + 36);
    put_u32(h + 40, data_bytes);

    std::fseek(d_fp, 0, SEEK_SET);
    std::fwrite(h, 1, HEADER_SIZE, d_fp);
}

bool wav_recorder_f::open(const std::string &filename)
{
    std::lock_guard<std::mutex> lock(d_mutex);

    if (d_fp)
        return false;

    d_fp = std::fopen(filename.c_str(), "wb");
    if (!d_fp)
    {
        std::cout << "Error opening " << filename << std::endl;
        return false;
    }

    d_data_bytes = 0;
    write_header(0);    // sizes are filled in by close()
    if (std::ferror(d_fp))
    {
        std::cout << "Error writing " << filename << std::endl;
        std::fclose(d_fp);
        d_fp = nullptr;
        return false;
    }

    return true;
}

void wav_recorder_f::close_locked()
{
    if (!d_fp)
        return;

    write_header((uint32_t) std::min(d_data_bytes, MAX_DATA_BYTES));
    std::fclose(d_fp);
    d_fp = nullptr;
}

void wav_recorder_f::close()
{
    std::lock_guard<std::mutex> lock(d_mutex);
    close_locked();
}

bool wav_recorder_f::is_open()
{
    std::lock_guard<std::mutex> lock(d_mutex);
    return d_fp != nullptr;
}

int wav_recorder_f::work(int noutput_items,
                         gr_vector_const_void_star &input_items,
                         gr_vector_void_star &output_items)
{
    (void) output_items;

    std::lock_guard<std::mutex> lock(d_mutex);

    if (!d_fp)
        return noutput_items;   // not recording: drop samples

    // Stop writing when the WAV size limit is reached
    const uint64_t bytes = (uint64_t) noutput_items * NUM_CHANNELS * BYTES_PER_SAMPLE;
    if (d_data_bytes + bytes > MAX_DATA_BYTES)
        return noutput_items;

    const float *left  = static_cast<const float *>(input_items[0]);
    const float *right = static_cast<const float *>(input_items[1]);

    d_buffer.resize((size_t) noutput_items * NUM_CHANNELS);
    for (int i = 0; i < noutput_items; i++)
    {
        float l = std::max(-1.0f, std::min(1.0f, left[i] * d_gain));
        float r = std::max(-1.0f, std::min(1.0f, right[i] * d_gain));
        d_buffer[2 * i]     = (int16_t) std::lrint(l * 32767.0f);
        d_buffer[2 * i + 1] = (int16_t) std::lrint(r * 32767.0f);
    }

    // WAV is little endian; swap on big endian hosts
    const uint16_t probe = 1;
    if (*reinterpret_cast<const unsigned char *>(&probe) == 0)
    {
        for (auto &s : d_buffer)
            s = (int16_t) (((uint16_t) s >> 8) | ((uint16_t) s << 8));
    }

    size_t written = std::fwrite(d_buffer.data(), sizeof(int16_t), d_buffer.size(), d_fp);
    d_data_bytes += written * sizeof(int16_t);

    if (written != d_buffer.size())
    {
        std::cout << "Error writing WAV file, recording stopped" << std::endl;
        close_locked();
    }

    return noutput_items;
}
