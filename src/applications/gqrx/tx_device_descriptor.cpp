/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * This file is part of Gqrx.
 *
 * Gqrx is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */
#include "tx_device_descriptor.h"

#include <osmosdr/device.h>

#include <exception>
#include <map>
#include <string>

namespace tx_device_descriptor
{

bool normalize_for_tx(const std::string &rx_descriptor,
                      std::string &tx_descriptor,
                      tx_device_identity::backend &backend,
                      std::string &reason)
{
    tx_descriptor.clear();
    backend = tx_device_identity::backend::unsupported;
    reason.clear();

    try
    {
        const osmosdr::device_t rx_device(rx_descriptor);
        std::map<std::string, std::string> normalized;
        const tx_device_identity::backend classified =
            tx_device_identity::normalize(rx_device, normalized, reason);
        if (classified == tx_device_identity::backend::unsupported)
            return false;

        osmosdr::device_t tx_device;
        for (const auto &entry : normalized)
            tx_device[entry.first] = entry.second;

        const std::string serialized = tx_device.to_string();
        if (serialized.empty())
        {
            reason = "normalized TX device descriptor is empty";
            return false;
        }

        // Do not let serializer/parser edge cases alter the identity that was
        // qualified above. Future sink construction receives only a
        // descriptor that round-trips to the exact normalized map.
        const osmosdr::device_t round_trip(serialized);
        const std::map<std::string, std::string> &round_trip_map = round_trip;
        if (round_trip_map != normalized)
        {
            reason = "normalized TX device descriptor failed round-trip";
            return false;
        }

        tx_descriptor = serialized;
        backend = classified;
        reason.clear();
        return true;
    }
    catch (const std::exception &error)
    {
        reason = std::string("TX device descriptor parsing failed: ") + error.what();
        return false;
    }
    catch (...)
    {
        reason = "TX device descriptor parsing failed with a non-standard exception";
        return false;
    }
}

} // namespace tx_device_descriptor
