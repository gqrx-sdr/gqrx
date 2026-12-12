/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 gqrx contributors.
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
#ifndef AUDIO_RECORDER_F_H
#define AUDIO_RECORDER_F_H

#include <gnuradio/sync_block.h>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

class audio_recorder_f;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<audio_recorder_f> audio_recorder_f_sptr;
#else
typedef std::shared_ptr<audio_recorder_f> audio_recorder_f_sptr;
#endif

audio_recorder_f_sptr make_audio_recorder_f(int sample_rate);

/*! \brief Permanent sink that records stereo audio in a WAV file.
 *  \ingroup INTERFACES
 *
 * This block is connected once (to the audio output of the demodulator chain)
 * and stays connected for the lifetime of the flow graph. Recording is
 * started and stopped in place through start_recording()/stop_recording(), so
 * no WAV sink/gain blocks are created or destroyed for each recording session.
 * This avoids the repeated graph rewiring (and source-stream interruptions
 * that come with it) for every recording toggle.
 *
 * The file is written as standard 16-bit PCM stereo WAV. The RIFF/fmt/data
 * headers are written at start and patched with the final data size<br>
 * on stop, so the file is valid both right after the process dies mid-record<br>
 * and when recording is stopped cleanly.
 */
class audio_recorder_f : public gr::sync_block
{
public:
    audio_recorder_f(int sample_rate);
    ~audio_recorder_f() override;

    /*! \brief Start recording to the given Filename.
     *  \param filename Destination path (created or overwritten).
     *  \param gain     Linear gain applied to both channels before PCM scaling.
     *  \returns true on success; false when the path is unusable or a
     *          recording is already in progress.
     */
    bool start_recording(const std::string &filename, float gain);

    /*! \brief Stop the current recording and finalize the file. */
    void stop_recording();

    /*! \brief Update the linear gain used for the current and future recordings. */
    void set_gain(float gain);

    /*! Returns true while a recording is active. */
    bool is_recording() const;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

private:
    void write_header();
    void update_header();

    mutable std::mutex d_mutex;
    int d_sample_rate;
    float d_gain;
    bool d_recording;
    FILE* d_fp;
    uint32_t d_bytes_written;
};

#endif // AUDIO_RECORDER_F_H
