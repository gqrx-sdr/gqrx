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
#ifndef WAV_SINK_F_H
#define WAV_SINK_F_H

#include <gnuradio/sync_block.h>

#include <cstdint>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>


class wav_sink_f;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<wav_sink_f> wav_sink_f_sptr;
#else
typedef std::shared_ptr<wav_sink_f> wav_sink_f_sptr;
#endif

wav_sink_f_sptr make_wav_sink_f(void);

class wav_sink_f : public gr::sync_block
{
public:
    wav_sink_f(void);
    ~wav_sink_f();

    bool start_recording(const std::string &filename, unsigned int sample_rate, float gain = 0.5f);
    void stop_recording(void);

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    std::mutex d_mutex;
    bool d_recording;
    float d_gain;
    uint32_t d_data_bytes;
    std::ofstream d_file;
    std::vector<int16_t> d_buf;
};


#endif // WAV_SINK_F_H
