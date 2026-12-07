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
#pragma once

#include <string>

namespace tx_device_support
{

/*! \brief Check whether an input device string is known to support transmit.
 *
 * The check is deliberately conservative: only devices explicitly known to
 * have a gr-osmosdr TX sink are accepted. This prevents the TX UI from being
 * shown for receive-only hardware.
 */
bool supports_tx(const std::string &device_string);

/*! \brief Get the driver name from an input device string. */
std::string driver_name(const std::string &device_string);

} // namespace tx_device_support
