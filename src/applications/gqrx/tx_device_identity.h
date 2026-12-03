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
#ifndef TX_DEVICE_IDENTITY_H
#define TX_DEVICE_IDENTITY_H

#include <algorithm>
#include <cctype>
#include <map>
#include <string>

/** Fail-closed classification of RX device arguments for TX reuse. */
class tx_device_identity
{
public:
    enum class backend {
        unsupported,
        uhd,
        hackrf,
        soapy_pluto
    };

    static backend classify(const std::map<std::string, std::string> &args,
                            std::string &reason)
    {
        // A configured RX descriptor must identify exactly one gr-osmosdr
        // source backend before we can reason about same-device TX. Counting
        // only TX-capable keys is unsafe: e.g. "rtl=0,hackrf=<serial>" would
        // otherwise appear to name one transmitter even though the RX
        // descriptor itself is ambiguous.
        static const char *const source_keys[] = {
            "file", "fcd", "rtl", "rtl_tcp", "uhd", "miri", "sdrplay",
            "hackrf", "bladerf", "rfspace", "sdr-iq", "sdr-ip", "netsdr",
            "cloudiq", "cloudsdr", "airspy", "airspyhf", "soapy",
            "redpitaya", "freesrp", "xtrx"
        };

        unsigned int source_key_count = 0;
        for (const char *key : source_keys)
        {
            if (args.count(key) != 0)
                ++source_key_count;
        }

        if (source_key_count != 1)
        {
            reason = source_key_count == 0
                ? "device has no explicit RX backend"
                : "device string contains multiple RX backend keys";
            return backend::unsupported;
        }

        if (args.count("uhd") != 0)
        {
            if (!has_value(args, "serial") && !has_value(args, "addr"))
            {
                reason = "UHD device has no stable serial or address selector";
                return backend::unsupported;
            }

            // Gqrx's TX graph owns one complex stream. gr-osmosdr consumes
            // nchan before constructing the UHD block, so silently dropping a
            // multi-channel RX selection could change channel topology.
            const auto nchan = args.find("nchan");
            if (nchan != args.end() &&
                !nchan->second.empty() &&
                nchan->second != "1")
            {
                reason = "multi-channel UHD descriptors are not supported for TX";
                return backend::unsupported;
            }

            reason.clear();
            return backend::uhd;
        }

        if (args.count("hackrf") != 0)
        {
            const auto it = args.find("hackrf");
            if (it != args.end() && it->second.size() >= 6)
            {
                reason.clear();
                return backend::hackrf;
            }
            reason = "HackRF selector is missing a stable serial suffix";
            return backend::unsupported;
        }

        if (args.count("soapy") != 0)
        {
            std::string driver = value(args, "driver");
            std::transform(driver.begin(), driver.end(), driver.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (driver != "plutosdr")
            {
                reason = "Soapy device is not a supported PlutoSDR backend";
                return backend::unsupported;
            }

            // SoapyPlutoSDR's registry actually filters discovery by URI or
            // hostname. serial/hw_serial are metadata, not proven selectors
            // for Device::make(), so serial-only descriptors could otherwise
            // reopen a default Pluto.
            if (has_value(args, "uri") || has_value(args, "hostname"))
            {
                reason.clear();
                return backend::soapy_pluto;
            }
            reason = "PlutoSDR has no backend-honored URI or hostname selector";
            return backend::unsupported;
        }

        reason = "device backend is not enabled for transmit";
        return backend::unsupported;
    }

    static backend normalize(const std::map<std::string, std::string> &args,
                             std::map<std::string, std::string> &normalized,
                             std::string &reason)
    {
        normalized.clear();
        const backend type = classify(args, reason);
        if (type == backend::unsupported)
            return type;

        switch (type)
        {
        case backend::uhd:
            normalized["uhd"] = "";
            copy_if_present(args, normalized, "serial");
            copy_if_present(args, normalized, "addr");
            // gr-osmosdr applies this after opening the chassis. Preserve the
            // explicit RF subdevice selection so TX cannot fall back to a
            // different daughterboard on multi-subdevice USRPs.
            copy_if_present(args, normalized, "subdev");
            break;

        case backend::hackrf:
            normalized["hackrf"] = value(args, "hackrf");
            break;

        case backend::soapy_pluto:
            normalized["soapy"] = "";
            normalized["driver"] = "plutosdr";
            copy_if_present(args, normalized, "uri");
            copy_if_present(args, normalized, "hostname");
            // Do not serialize discovery metadata as if it selected hardware.
            break;

        case backend::unsupported:
            break;
        }

        return type;
    }

private:
    static void copy_if_present(
        const std::map<std::string, std::string> &source,
        std::map<std::string, std::string> &destination,
        const std::string &key)
    {
        const auto it = source.find(key);
        if (it != source.end() && !it->second.empty())
            destination[key] = it->second;
    }

    static std::string value(const std::map<std::string, std::string> &args,
                             const std::string &key)
    {
        const auto it = args.find(key);
        return it == args.end() ? std::string() : it->second;
    }

    static bool has_value(const std::map<std::string, std::string> &args,
                          const std::string &key)
    {
        return !value(args, key).empty();
    }
};

#endif // TX_DEVICE_IDENTITY_H
