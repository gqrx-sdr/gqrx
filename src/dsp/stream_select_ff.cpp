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
#include <gnuradio/io_signature.h>
#include "dsp/stream_select_ff.h"

stream_select_ff_sptr make_stream_select_ff(int num_inputs, int initial)
{
    return gnuradio::get_initial_sptr(new stream_select_ff(num_inputs, initial));
}

stream_select_ff::stream_select_ff(int num_inputs, int initial)
    : gr::sync_block("stream_select_ff",
                     gr::io_signature::make(num_inputs, num_inputs, sizeof(float)),
                     gr::io_signature::make(1, 1, sizeof(float))),
      d_num_inputs(num_inputs),
      d_index(0)
{
    set_input(initial);
}

stream_select_ff::~stream_select_ff()
{
}

void stream_select_ff::set_input(int index)
{
    if (index >= 0 && index < d_num_inputs)
        d_index.store(index);
}

int stream_select_ff::work(int noutput_items,
                           gr_vector_const_void_star &input_items,
                           gr_vector_void_star &output_items)
{
    const float *in = static_cast<const float *>(input_items[d_index.load()]);
    float *out = static_cast<float *>(output_items[0]);

    std::copy(in, in + noutput_items, out);

    // sync_block consumes noutput_items from every input
    return noutput_items;
}
