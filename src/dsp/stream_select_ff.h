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
#ifndef STREAM_SELECT_FF_H
#define STREAM_SELECT_FF_H

#include <atomic>
#include <gnuradio/sync_block.h>

class stream_select_ff;

#if GNURADIO_VERSION < 0x030900
typedef boost::shared_ptr<stream_select_ff> stream_select_ff_sptr;
#else
typedef std::shared_ptr<stream_select_ff> stream_select_ff_sptr;
#endif

/*! \brief Create a new stream selector.
 *  \param num_inputs Number of float input streams.
 *  \param initial Index of the input passed through at start.
 */
stream_select_ff_sptr make_stream_select_ff(int num_inputs, int initial = 0);

/*! \brief Pass one of N equal-rate float streams to the output.
 *
 * All inputs are consumed at the same rate and only the selected one is
 * copied to the output. The selection can be changed with set_input() while
 * the flow graph is running, so switching between parallel demodulators does
 * not require lock()/unlock() or stop()/start() of the top block.
 *
 * Restarting the flow graph also restarts the signal source, which makes
 * some sources (e.g. SoapyRemote) crash when the network link is unstable.
 * See https://github.com/gqrx-sdr/gqrx/issues/1445
 *
 * Unlike gr::blocks::selector, this is a sync block: it waits for items on
 * every input and consumes them all equally, so an idle branch can never
 * back up its upstream buffer, and behaviour is the same on all supported
 * GNU Radio versions.
 */
class stream_select_ff : public gr::sync_block
{
    friend stream_select_ff_sptr make_stream_select_ff(int num_inputs, int initial);

protected:
    stream_select_ff(int num_inputs, int initial);

public:
    ~stream_select_ff() override;

    int work(int noutput_items,
             gr_vector_const_void_star &input_items,
             gr_vector_void_star &output_items) override;

    /*! \brief Select the input to pass through. Out of range values are ignored. */
    void set_input(int index);
    int  input() const { return d_index.load(); }

private:
    int               d_num_inputs;
    std::atomic<int>  d_index;
};

#endif // STREAM_SELECT_FF_H
