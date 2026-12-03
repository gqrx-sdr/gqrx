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
#ifndef TX_DEVICE_DESCRIPTOR_H
#define TX_DEVICE_DESCRIPTOR_H

#include "tx_device_identity.h"

#include <string>

namespace tx_device_descriptor
{

/**
 * Parse an RX device string with gr-osmosdr's own grammar and build the
 * minimal stable identity descriptor that is allowed to reach TX code.
 *
 * On every failure, tx_descriptor is empty and backend is unsupported.
 */
bool normalize_for_tx(const std::string &rx_descriptor,
                      std::string &tx_descriptor,
                      tx_device_identity::backend &backend,
                      std::string &reason);

} // namespace tx_device_descriptor

#endif // TX_DEVICE_DESCRIPTOR_H
