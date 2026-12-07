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
#include <gnuradio/blocks/vector_source.h>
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
        // A 1 kHz tone so we can tell modulation apart from a stuck carrier.
        std::vector<float> tone(4800);
        for (size_t i = 0; i < tone.size(); i++)
            tone[i] = 0.8f * sinf(2.0f * (float)M_PI * 1000.0f * i / 48000.0f);
        auto audio = gr::blocks::vector_source_f::make(tone, true);

        /* The file sink is a gr-osmosdr sink, so this exercises the real
         * transmitter graph (audio input, modulator, gains and sink) without
         * requiring an SDR. */
        tx.start(std::string("file=") + TX_FILE,
                 tx_modulator::MODE_AM,
                 100000000.0,
                 0.0,
                 1.0f,
                 0.0f,
                 audio);

        if (!tx.is_running())
        {
            std::printf("FAIL: transmitter does not report running\n");
            return 1;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        tx.stop();

        if (tx.is_running())
        {
            std::printf("FAIL: transmitter still running after stop\n");
            return 1;
        }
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
        std::vector<gr_complex> samples(10000);
        file.read(reinterpret_cast<char *>(samples.data()),
                  (std::streamsize)(samples.size() * sizeof(gr_complex)));

        double sum = 0.0;
        float min_mag = 1e9f;
        float max_mag = 0.0f;
        for (const gr_complex &sample : samples)
        {
            float mag = std::abs(sample);
            sum += (double)mag;
            min_mag = std::min(min_mag, mag);
            max_mag = std::max(max_mag, mag);
        }

        const double mean = sum / (double)samples.size();
        std::printf("AM carrier magnitude: %.3f (expected ~0.5)\n", mean);
        std::printf("AM envelope: min=%.3f max=%.3f\n",
                    (double)min_mag, (double)max_mag);

        if (mean < 0.35 || mean > 0.60)
        {
            std::printf("FAIL: unexpected AM carrier level\n");
            failures++;
        }

        if (max_mag - min_mag < 0.2f)
        {
            std::printf("FAIL: no modulation in TX output\n");
            failures++;
        }
    }

    const std::streamoff size_after_stop = size;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    file.clear();
    file.seekg(0, std::ios::end);
    if (file.tellg() != size_after_stop)
    {
        std::printf("FAIL: TX file grew after stop\n");
        failures++;
    }

    file.close();

    // A bad device should throw and leave the chain stopped.
    try
    {
        auto audio = gr::blocks::vector_source_f::make(std::vector<float>(48, 0.0f), true);
        tx.start("nosuchdriver=0", tx_modulator::MODE_AM,
                 100000000.0, 0.0, 1.0f, 0.0f, audio);
        std::printf("FAIL: bad device did not throw\n");
        failures++;
        tx.stop();
    }
    catch (std::exception &)
    {
        if (tx.is_running())
        {
            std::printf("FAIL: running after failed start\n");
            failures++;
        }
    }

    std::remove(TX_FILE);

    if (failures > 0)
        return 1;

    std::printf("All transmitter checks passed\n");
    return 0;
}
