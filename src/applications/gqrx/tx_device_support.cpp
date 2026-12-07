/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Md. Fazlul Karim.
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
#include "applications/gqrx/tx_device_support.h"

#include <algorithm>
#include <cctype>
#include <vector>

#ifdef HAVE_SOAPYSDR
#include <SoapySDR/Constants.h>
#include <SoapySDR/Device.hpp>
#endif

namespace {

std::string trim_copy(const std::string &s)
{
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
        ++start;

    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
        --end;

    return s.substr(start, end - start);
}

std::string to_lower_copy(std::string s)
{
    for (char &ch : s)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string unquote_copy(const std::string &s)
{
    if (s.size() >= 2)
    {
        char first = s.front();
        char last = s.back();
        if ((first == '\'' && last == '\'') || (first == '"' && last == '"'))
            return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string unwrap_whole_quoted_devstr(const std::string &s)
{
    std::string trimmed = trim_copy(s);
    if (trimmed.size() < 2)
        return trimmed;

    char q = trimmed.front();
    if ((q != '\'' && q != '"') || trimmed.back() != q)
        return trimmed;

    // Check whether the opening quote spans the entire string (e.g. CIoConfig::escapeDevstr).
    for (size_t i = 1; i + 1 < trimmed.size(); ++i)
    {
        if (trimmed[i] == '\\')
        {
            ++i;
            continue;
        }
        if (trimmed[i] == q)
            return trimmed;
    }

    std::string out;
    out.reserve(trimmed.size() - 2);
    for (size_t i = 1; i + 1 < trimmed.size(); ++i)
    {
        if (trimmed[i] == '\\' && i + 2 < trimmed.size())
            ++i;
        out.push_back(trimmed[i]);
    }
    return out;
}

tx_device_profile make_unsupported_profile()
{
    return tx_device_profile{false, false, 0.0, 0.0, 0, 0, ""};
}

tx_device_profile profile_for_known_tx_driver(const std::string &drv)
{
    if (drv == "uhd")
        return tx_device_profile{true, false, 1000000.0, 200000.0, 10, 15, "uhd"};

    if (drv == "hackrf")
        return tx_device_profile{true, true, 2000000.0, 250000.0, 25, 45, "hackrf"};

    if (drv == "plutosdr" || drv == "ad9361" || drv == "iio")
        return tx_device_profile{true, false, 1000000.0, 200000.0, 15, 35, "plutosdr"};

    if (drv == "lime" || drv == "lms7" || drv == "limesdr")
        return tx_device_profile{true, false, 1000000.0, 200000.0, 15, 35, "lime"};

    if (drv == "bladerf")
        return tx_device_profile{true, false, 1000000.0, 200000.0, 15, 30, "bladerf"};

    if (drv == "freesrp" || drv == "redpitaya" || drv == "xtrx")
        return tx_device_profile{true, false, 1000000.0, 200000.0, 15, 30, drv};

    return make_unsupported_profile();
}

bool is_known_rx_only_driver(const std::string &drv)
{
    static const char *const kRxOnly[] = {
        "file", "rtl", "rtl_tcp", "rtlsdr", "fcd", "fcdpp",
        "airspy", "airspyhf", "sdrplay", "miri", "rfspace",
        "sdr-iq", "sdr-ip", "netsdr", "cloudiq", "perseus",
        "osmosdr", "audio", "null"
    };
    for (const char *name : kRxOnly)
    {
        if (drv == name)
            return true;
    }
    return false;
}

} // namespace

std::map<std::string, std::string> parse_osmosdr_device_args(const std::string &devstr)
{
    std::map<std::string, std::string> result;
    std::vector<std::string> tokens;
    std::string current;
    std::string unwrapped = unwrap_whole_quoted_devstr(devstr);
    char quote_char = '\0';
    bool escaped = false;

    for (char ch : unwrapped)
    {
        if (escaped)
        {
            current.push_back(ch);
            escaped = false;
            continue;
        }
        if (ch == '\\')
        {
            escaped = true;
            continue;
        }
        if (quote_char != '\0')
        {
            current.push_back(ch);
            if (ch == quote_char)
                quote_char = '\0';
            continue;
        }
        if (ch == '\'' || ch == '"')
        {
            quote_char = ch;
            current.push_back(ch);
            continue;
        }
        if (ch == ',')
        {
            tokens.push_back(current);
            current.clear();
            continue;
        }
        current.push_back(ch);
    }
    tokens.push_back(current);

    for (const std::string &raw_tok : tokens)
    {
        std::string tok = trim_copy(raw_tok);
        if (tok.empty())
            continue;

        size_t eq = tok.find('=');
        if (eq == std::string::npos)
        {
            std::string key = to_lower_copy(unquote_copy(tok));
            if (!key.empty())
                result[key] = "";
        }
        else
        {
            std::string key = to_lower_copy(trim_copy(tok.substr(0, eq)));
            std::string val = unquote_copy(trim_copy(tok.substr(eq + 1)));
            if (!key.empty())
                result[key] = val;
        }
    }
    return result;
}

tx_device_profile get_tx_device_profile(const std::string &devstr, bool query_hardware)
{
    if (trim_copy(devstr).empty())
        return make_unsupported_profile();

    std::map<std::string, std::string> args = parse_osmosdr_device_args(devstr);
    if (args.empty())
        return make_unsupported_profile();

    // Explicit RX-only gr-osmosdr sources must never activate TX.
    for (const auto &kv : args)
    {
        if (is_known_rx_only_driver(kv.first))
            return make_unsupported_profile();
    }

    // Direct gr-osmosdr sink driver keys (uhd, hackrf, plutosdr, bladerf, lime, freesrp, redpitaya, xtrx).
    static const char *const kDirectTxDrivers[] = {
        "uhd", "hackrf", "plutosdr", "bladerf", "lime", "freesrp", "redpitaya", "xtrx"
    };
    for (const char *drv : kDirectTxDrivers)
    {
        if (args.find(drv) != args.end())
            return profile_for_known_tx_driver(drv);
    }

    // SoapySDR wrapper: soapy=...[,driver=<soapy_driver>,...]
    auto soapy_it = args.find("soapy");
    if (soapy_it != args.end())
    {
        std::string sub_driver;
        auto drv_it = args.find("driver");
        if (drv_it != args.end())
            sub_driver = to_lower_copy(drv_it->second);

        if (!sub_driver.empty() && is_known_rx_only_driver(sub_driver))
            return make_unsupported_profile();

        tx_device_profile prof = sub_driver.empty()
            ? tx_device_profile{true, false, 1000000.0, 200000.0, 15, 30, "soapy"}
            : profile_for_known_tx_driver(sub_driver);

        // Unknown Soapy driver name: only allow if SoapySDR confirms TX channels or when known TX driver matched.
        if (!sub_driver.empty() && !prof.supported)
        {
#ifdef HAVE_SOAPYSDR
            if (query_hardware)
            {
                SoapySDR::Kwargs kwargs;
                for (const auto &kv : args)
                {
                    if (kv.first == "soapy")
                        continue;
                    kwargs[kv.first] = kv.second;
                }
                try
                {
                    SoapySDR::Device *dev = SoapySDR::Device::make(kwargs);
                    if (dev != nullptr)
                    {
                        size_t tx_chans = dev->getNumChannels(SOAPY_SDR_TX);
                        SoapySDR::Device::unmake(dev);
                        if (tx_chans > 0)
                            return tx_device_profile{true, false, 1000000.0, 200000.0, 15, 30, sub_driver};
                    }
                }
                catch (...)
                {
                }
            }
#else
            (void)query_hardware;
#endif
            return make_unsupported_profile();
        }

#ifdef HAVE_SOAPYSDR
        if (query_hardware)
        {
            SoapySDR::Kwargs kwargs;
            for (const auto &kv : args)
            {
                if (kv.first == "soapy")
                    continue;
                kwargs[kv.first] = kv.second;
            }
            try
            {
                SoapySDR::Device *dev = SoapySDR::Device::make(kwargs);
                if (dev == nullptr)
                    return make_unsupported_profile();
                size_t tx_chans = dev->getNumChannels(SOAPY_SDR_TX);
                SoapySDR::Device::unmake(dev);
                if (tx_chans == 0)
                    return make_unsupported_profile();
            }
            catch (...)
            {
                return make_unsupported_profile();
            }
        }
#endif
        // Require either a recognized TX sub-driver or live SoapySDR verification.
        if (sub_driver.empty() && !query_hardware)
            return make_unsupported_profile();

        return prof;
    }

    return make_unsupported_profile();
}

bool is_tx_supported_device(const std::string &devstr, bool query_hardware)
{
    return get_tx_device_profile(devstr, query_hardware).supported;
}
