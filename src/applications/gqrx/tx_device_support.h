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
#ifndef TX_DEVICE_SUPPORT_H
#define TX_DEVICE_SUPPORT_H

#include <map>
#include <string>

/**
 * @brief Hardware transmit characteristics for an SDR device string.
 */
struct tx_device_profile
{
    bool        supported;            /*!< True if device driver supports TX. */
    bool        half_duplex;          /*!< True if RX source must release USB handle during TX (e.g. HackRF). */
    double      default_sample_rate;  /*!< Recommended TX baseband rate in S/s. */
    double      default_lo_offset;    /*!< Recommended TX LO offset in Hz to avoid DC feedthrough. */
    int         lead_silence_ms;      /*!< Zero-pad duration before burst audio (ms). */
    int         tail_silence_ms;      /*!< Zero-pad duration flushed before stopping sink (ms). */
    std::string driver;               /*!< Canonical driver identifier (uhd, hackrf, plutosdr, lime, bladerf, ...). */
};

/**
 * @brief Parse a gr-osmosdr device argument string into lowercase keys and raw values.
 *
 * Respects single- and double-quoted argument values (e.g. device='...').
 * Bare tokens without '=' are stored with an empty string value.
 */
std::map<std::string, std::string> parse_osmosdr_device_args(const std::string &devstr);

/**
 * @brief Inspect a gr-osmosdr device string and determine TX capability and hardware defaults.
 *
 * NOTE: We intentionally validate the driver arguments BEFORE calling osmosdr::sink::make(),
 * because passing an RX-only string such as "rtl=0" to osmosdr::sink::make() does not fail in
 * gr-osmosdr; instead gr-osmosdr ignores unknown sink args and falls back to opening the first
 * TX-capable SDR attached to the host.
 *
 * @param devstr           gr-osmosdr device string (e.g. "uhd,type=b200", "hackrf=0", "plutosdr").
 * @param query_hardware   When true and SoapySDR headers are available, also verifies that a
 *                         "soapy=..." device actually exposes >= 1 TX channel.
 */
tx_device_profile get_tx_device_profile(const std::string &devstr, bool query_hardware = false);

/**
 * @brief Convenience check returning true only if devstr names a TX-capable SDR.
 */
bool is_tx_supported_device(const std::string &devstr, bool query_hardware = false);

#endif // TX_DEVICE_SUPPORT_H
