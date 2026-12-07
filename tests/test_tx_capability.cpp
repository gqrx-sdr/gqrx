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
#include <string>

#include "applications/gqrx/tx_device_support.h"
#include "test_util.h"

static void test_tx_capable_devices()
{
    CHECK(is_tx_supported_device("uhd,type=b200"));
    CHECK(is_tx_supported_device("uhd"));
    CHECK(is_tx_supported_device("plutosdr"));
    CHECK(is_tx_supported_device("plutosdr,uri=usb:6.36.5"));
    CHECK(is_tx_supported_device("lime"));
    CHECK(is_tx_supported_device("bladerf=0"));
    CHECK(is_tx_supported_device("hackrf=0"));
    CHECK(is_tx_supported_device("hackrf"));
}

static void test_rx_only_devices_rejected()
{
    // osmosdr::sink::make() silently falls back to any attached TX-capable
    // radio when handed these strings, so they must never reach it.
    CHECK(!is_tx_supported_device(""));
    CHECK(!is_tx_supported_device("rtl=0"));
    CHECK(!is_tx_supported_device("rtl=0,buffers=64"));
    CHECK(!is_tx_supported_device("rtl_tcp=127.0.0.1:1234,psize=16384"));
    CHECK(!is_tx_supported_device("airspy=0"));
    CHECK(!is_tx_supported_device("airspyhf=0"));
    CHECK(!is_tx_supported_device("sdrplay"));
    CHECK(!is_tx_supported_device("fcd=0"));
    CHECK(!is_tx_supported_device("miri=0"));
    CHECK(!is_tx_supported_device("file=/tmp/capture.raw,freq=428e6,rate=1e6,repeat=true"));
    CHECK(!is_tx_supported_device("rtl=0,driver=hackrf"));
}

static void test_half_duplex_profile()
{
    tx_device_profile hackrf = get_tx_device_profile("hackrf=0");
    CHECK(hackrf.supported);
    CHECK(hackrf.half_duplex);
    CHECK(hackrf.driver == "hackrf");
    CHECK(hackrf.default_sample_rate >= 1.0e6);
    CHECK(hackrf.default_lo_offset > 0.0);
    CHECK(hackrf.lead_silence_ms > 0);
    CHECK(hackrf.tail_silence_ms > 0);

    const char *full_duplex[] = {"uhd,type=b200", "plutosdr", "lime", "bladerf=0"};
    for (const char *dev : full_duplex)
    {
        tx_device_profile prof = get_tx_device_profile(dev);
        CHECK(prof.supported);
        CHECK(!prof.half_duplex);
        // the offset has to fit inside the transmit sample rate
        CHECK(prof.default_lo_offset < 0.5 * prof.default_sample_rate);
    }
}

static void test_soapy_devices()
{
    CHECK(is_tx_supported_device("soapy=0,driver=hackrf"));
    CHECK(get_tx_device_profile("soapy=0,driver=hackrf").half_duplex);
    CHECK(is_tx_supported_device("soapy=0,driver=plutosdr"));
    CHECK(is_tx_supported_device("soapy=0,driver=lime"));
    CHECK(is_tx_supported_device("soapy=0,driver=bladerf"));
    CHECK(is_tx_supported_device("soapy=0,driver=uhd"));

    CHECK(!is_tx_supported_device("soapy=0,driver=rtlsdr"));
    CHECK(!is_tx_supported_device("soapy=0,driver=airspy"));
    CHECK(!is_tx_supported_device("soapy=0,driver=sdrplay"));

    // Without a driver name or live hardware verification we cannot know.
    CHECK(!is_tx_supported_device("soapy=0"));
    CHECK(!is_tx_supported_device("soapy=0,driver=no_such_driver"));
}

static void test_quoted_device_strings()
{
    // Strings picked from the device drop-down are wrapped in quotes when
    // they contain spaces (see CIoConfig::escapeDevstr).
    CHECK(is_tx_supported_device("'soapy=0,driver=hackrf,product=HackRF One'"));
    CHECK(!is_tx_supported_device("'soapy=0,driver=rtlsdr,product=Generic RTL2832U OEM'"));

    // A comma inside a quoted value must not split the argument.
    CHECK(is_tx_supported_device("soapy=0,driver=hackrf,label='HackRF, rev 4'"));
}

static void test_argument_parser()
{
    auto args = parse_osmosdr_device_args("UHD,Type=b200,serial=ABC123");
    CHECK(args.count("uhd") == 1);
    CHECK(args["type"] == "b200");
    CHECK(args["serial"] == "ABC123");

    args = parse_osmosdr_device_args("soapy=0,label='a,b c',driver=hackrf");
    CHECK(args["label"] == "a,b c");
    CHECK(args["driver"] == "hackrf");

    CHECK(parse_osmosdr_device_args("").empty());
    CHECK(parse_osmosdr_device_args("  ,  ").empty());
}

int main()
{
    test_tx_capable_devices();
    test_rx_only_devices_rejected();
    test_half_duplex_profile();
    test_soapy_devices();
    test_quoted_device_strings();
    test_argument_parser();
    return test_result();
}
