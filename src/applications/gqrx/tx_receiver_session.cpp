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
#include "applications/gqrx/tx_runtime.h"

#include <exception>

receiver_tx_session::receiver_tx_session(receiver &rx)
    : d_rx(rx)
{
}

bool receiver_tx_session::snapshot(receiver::input_source_state &state,
                                   std::string &error)
{
    return d_rx.snapshot_input_source(state, error);
}

bool receiver_tx_session::stop(std::string &error)
{
    error.clear();
    try
    {
        d_rx.stop();
        return true;
    }
    catch (const std::exception &exception)
    {
        error = std::string("RX stop threw: ") + exception.what();
    }
    catch (...)
    {
        error = "RX stop threw a non-standard exception";
    }
    return false;
}

bool receiver_tx_session::release(const receiver::input_source_state &state,
                                  std::string &error)
{
    return d_rx.release_input_source(state, error);
}

tx_transition_ops::acquire_result receiver_tx_session::restore(
    const receiver::input_source_state &state,
    std::string &error)
{
    switch (d_rx.restore_input_source(state, error))
    {
    case receiver::source_acquire_result::acquired:
        return tx_transition_ops::acquire_result::acquired;
    case receiver::source_acquire_result::not_acquired:
        return tx_transition_ops::acquire_result::not_acquired;
    case receiver::source_acquire_result::uncertain:
        return tx_transition_ops::acquire_result::uncertain;
    }
    return tx_transition_ops::acquire_result::uncertain;
}

bool receiver_tx_session::start(std::string &error)
{
    error.clear();
    try
    {
        d_rx.start();
        return true;
    }
    catch (const std::exception &exception)
    {
        error = std::string("RX start threw: ") + exception.what();
    }
    catch (...)
    {
        error = "RX start threw a non-standard exception";
    }
    return false;
}

