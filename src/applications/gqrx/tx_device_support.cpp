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
#include <cctype>

#include "applications/gqrx/tx_device_support.h"

namespace tx_device_support
{

static std::string lowercase(const std::string &text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return result;
}

std::string driver_name(const std::string &device_string)
{
    std::string dev = lowercase(device_string);

    std::string::size_type start = dev.find_first_not_of(" \t");
    if (start == std::string::npos)
        return "";

    std::string::size_type end = dev.find_first_of("=,", start);
    if (end == std::string::npos)
        end = dev.size();

    return dev.substr(start, end - start);
}

bool supports_tx(const std::string &device_string)
{
    const std::string driver = driver_name(device_string);

    /* Devices with a native gr-osmosdr TX sink. LimeSDR and bladeRF are
     * included because they share the same sink API and are commonly
     * available; they are optional in the feature request. */
    if (driver == "uhd" ||
        driver == "hackrf" ||
        driver == "plutosdr" ||
        driver == "lime" ||
        driver == "bladerf")
    {
        return true;
    }

    /* SoapySDR device strings do not always start with the real driver name,
     * e.g. "soapy=driver=plutosdr". Only accept Soapy strings that name a
     * known transceiver. */
    if (driver == "soapy")
    {
        const std::string dev = lowercase(device_string);
        if (dev.find("plutosdr") != std::string::npos ||
            dev.find("limesdr") != std::string::npos ||
            dev.find("lime") != std::string::npos ||
            dev.find("bladerf") != std::string::npos ||
            dev.find("usrp") != std::string::npos ||
            dev.find("uhd") != std::string::npos ||
            dev.find("hackrf") != std::string::npos)
        {
            return true;
        }
    }

    return false;
}

} // namespace tx_device_support
