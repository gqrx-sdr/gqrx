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
#ifndef WAV_RECORDER_F_H
#define WAV_RECORDER_F_H

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>
#include <gnuradio/sync_block.h>

class wav_recorder_f;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<wav_recorder_f> wav_recorder_f_sptr;
#else
typedef std::shared_ptr<wav_recorder_f> wav_recorder_f_sptr;
#endif

/*! \brief Create a new stereo WAV recorder.
 *  \param sample_rate Audio sample rate written to the WAV header.
 *  \param gain Gain applied to the samples before conversion to 16 bit.
 */
wav_recorder_f_sptr make_wav_recorder_f(unsigned int sample_rate, float gain);

/*! \brief Stereo 16 bit PCM WAV recorder that can stay connected.
 *
 * The block is connected to the audio outputs once and stays in the flow
 * graph. Recording is started and stopped with open() and close() while the
 * flow graph is running. When no file is open the samples are dropped.
 *
 * This replaces creating and connecting a gr::blocks::wavfile_sink for each
 * recording, which needed lock()/unlock() of the top block and restarted the
 * signal source. See https://github.com/gqrx-sdr/gqrx/issues/1445
 */
class wav_recorder_f : public gr::sync_block
{
    friend wav_recorder_f_sptr make_wav_recorder_f(unsigned int sample_rate, float gain);

protected:
    wav_recorder_f(unsigned int sample_rate, float gain);

public:
    ~wav_recorder_f() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

    /*! \brief Start recording to a new file.
     *  \returns false if the file could not be created or a file is already open.
     */
    bool open(const std::string &filename);

    /*! \brief Finish the WAV header and close the file. */
    void close();

    bool is_open();

private:
    void write_header(uint32_t data_bytes);
    void close_locked();

    unsigned int          d_sample_rate;
    float                 d_gain;
    std::mutex            d_mutex;      /*!< Protects d_fp and d_data_bytes. */
    FILE                 *d_fp;
    uint64_t              d_data_bytes;
    std::vector<int16_t>  d_buffer;
};

#endif // WAV_RECORDER_F_H
