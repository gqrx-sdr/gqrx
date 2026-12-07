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
#include <gnuradio/blocks/null_source.h>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <thread>
#include <vector>

#include "applications/gqrx/transmitter.h"

static const char *TX_FILE = "/tmp/gqrx-tx-test.iq";

int main()
{
    std::remove(TX_FILE);

    int failures = 0;
    transmitter tx;

    try
    {
        auto zeros = gr::blocks::null_source::make(sizeof(float));

        /* The file sink is a gr-osmosdr sink, so this exercises the real
         * transmitter graph (audio input, modulator, gains and sink) without
         * requiring an SDR. */
        tx.start(std::string("file=") + TX_FILE,
                 tx_modulator::MODE_AM,
                 100000000.0,
                 0.0,
                 1.0f,
                 0.0f,
                 zeros);

        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        tx.stop();
    }
    catch (std::exception &e)
    {
        std::printf("FAIL: could not start the transmitter: %s\n", e.what());
        return 1;
    }

    std::ifstream file(TX_FILE, std::ios::binary);
    if (!file)
    {
        std::printf("FAIL: no TX output file\n");
        return 1;
    }

    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    std::printf("TX file size: %lld bytes\n", (long long)size);

    if (size < 80000 || (size % (std::streamoff)sizeof(gr_complex)) != 0)
    {
        std::printf("FAIL: TX file is too small or not complex float\n");
        failures++;
    }
    else
    {
        file.seekg(size / 2, std::ios::beg);
        std::vector<gr_complex> samples(2000);
        file.read(reinterpret_cast<char *>(samples.data()),
                  (std::streamsize)(samples.size() * sizeof(gr_complex)));

        double sum = 0.0;
        for (const gr_complex &sample : samples)
            sum += (double)std::abs(sample);

        const double mean = sum / (double)samples.size();
        std::printf("AM carrier magnitude: %.3f (expected ~0.5)\n", mean);

        if (mean < 0.45 || mean > 0.55)
        {
            std::printf("FAIL: unexpected AM carrier level\n");
            failures++;
        }
    }

    file.close();
    std::remove(TX_FILE);

    if (failures > 0)
        return 1;

    std::printf("All transmitter checks passed\n");
    return 0;
}
