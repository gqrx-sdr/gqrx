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
#ifndef TX_TRANSITION_H
#define TX_TRANSITION_H

#include <cstdint>
#include <exception>
#include <string>

/** Operations that transfer exclusive ownership between RX and TX. */
class tx_transition_ops
{
public:
    /**
     * Acquisition has three outcomes because "false" is insufficient for
     * half-duplex hardware. not_acquired is a strong guarantee that this call
     * acquired no ownership and retained no partial handle. uncertain means
     * ownership may have changed and the controller must fail closed.
     *
     * Implementations may also throw. tx_transition converts an exception from
     * an acquire operation to uncertain and an exception from any other
     * operation to a normal operation failure at the state-machine boundary.
     */
    enum class acquire_result {
        acquired,
        not_acquired,
        uncertain
    };

    virtual ~tx_transition_ops() {}

    /**
     * Side-effect-free TX preflight. Implementations may validate settings,
     * device identity and capture the current RX state, but must not stop the
     * RX graph or change hardware ownership. A failure therefore leaves the
     * controller safely in RX rather than entering FAULT.
     */
    virtual bool prepare_tx(std::string &error) = 0;
    virtual bool stop_rx(std::string &error) = 0;
    virtual bool release_rx(std::string &error) = 0;
    virtual acquire_result acquire_tx(std::string &error) = 0;
    virtual bool start_tx(std::string &error) = 0;
    virtual bool stop_tx(std::string &error) = 0;
    virtual bool abort_tx(std::string &error) = 0;
    virtual bool release_tx(std::string &error) = 0;
    virtual acquire_result acquire_rx(std::string &error) = 0;
    virtual bool start_rx(std::string &error) = 0;
};

/**
 * Fail-closed RX/TX ownership transition controller.
 *
 * An operation failure is treated as state uncertainty unless the controller
 * can prove that TX was never acquired/started and RX was successfully
 * reacquired. FAULT is deliberately sticky; recovery is a higher-level
 * operation that must first establish the physical device state rather than
 * merely changing an enum value.
 */
class tx_transition
{
public:
    enum class state {
        rx,
        switching_to_tx,
        tx,
        switching_to_rx,
        fault
    };

    typedef std::uint64_t owner_id;
    static constexpr owner_id no_owner = 0;

    explicit tx_transition(tx_transition_ops &ops) :
        d_ops(ops),
        d_state(state::rx),
        d_owner(no_owner)
    {
    }

    state current_state() const { return d_state; }
    owner_id owner() const { return d_owner; }
    const std::string &last_error() const { return d_error; }

    bool key(owner_id owner)
    {
        if (owner == no_owner)
            return reject("PTT requester has no owner identity");
        if (d_state == state::tx && d_owner == owner)
            return true;
        if (d_state != state::rx || d_owner != no_owner)
            return reject("PTT requested while transmitter is owned or unavailable");

        d_error.clear();
        std::string error;
        if (!call_bool(&tx_transition_ops::prepare_tx, "prepare TX", error))
            return reject("PTT preflight failed without changing ownership: " + error);

        d_owner = owner;
        d_state = state::switching_to_tx;

        if (!call_bool(&tx_transition_ops::stop_rx, "stop RX", error))
            return enter_fault("stop RX failed; RX state is uncertain: " + error);

        if (!call_bool(&tx_transition_ops::release_rx, "release RX", error))
            return enter_fault("release RX failed; hardware ownership is uncertain: " + error);

        const tx_transition_ops::acquire_result tx_acquire =
            call_acquire(&tx_transition_ops::acquire_tx, "acquire TX", error);
        if (tx_acquire == tx_transition_ops::acquire_result::not_acquired)
            return recover_rx("acquire TX failed without taking ownership: " + error);
        if (tx_acquire != tx_transition_ops::acquire_result::acquired)
            return enter_fault("acquire TX left hardware ownership uncertain: " + error);

        if (!call_bool(&tx_transition_ops::start_tx, "start TX", error))
        {
            const std::string primary = "start TX failed: " + error;
            std::string cleanup_error;
            const bool aborted =
                call_bool(&tx_transition_ops::abort_tx, "abort TX cleanup", cleanup_error);
            const std::string abort_error = cleanup_error;
            const bool released =
                call_bool(&tx_transition_ops::release_tx, "release TX cleanup", cleanup_error);
            if (!aborted)
                return enter_fault(primary + "; TX abort during cleanup failed: " +
                                   abort_error +
                                   (released ? std::string()
                                             : "; TX release during cleanup failed: " +
                                                   cleanup_error));
            if (!released)
                return enter_fault(primary + "; TX release during cleanup failed: " +
                                   cleanup_error);
            return recover_rx(primary);
        }

        d_state = state::tx;
        return true;
    }

    bool unkey(owner_id owner)
    {
        if (owner == no_owner)
            return reject("PTT release has no owner identity");
        if (d_state == state::rx && d_owner == no_owner)
            return true;
        if (d_state != state::tx || d_owner != owner)
            return reject("PTT release requested by non-owner or outside TX state");

        d_state = state::switching_to_rx;
        d_error.clear();
        std::string error;

        if (!call_bool(&tx_transition_ops::stop_tx, "stop TX", error))
        {
            const std::string primary =
                "stop TX failed; RF state is uncertain: " + error;
            std::string cleanup_error;
            const bool aborted =
                call_bool(&tx_transition_ops::abort_tx, "abort TX cleanup", cleanup_error);
            const std::string abort_error = cleanup_error;
            const bool released =
                call_bool(&tx_transition_ops::release_tx, "release TX cleanup", cleanup_error);

            if (!aborted)
                return enter_fault(primary + "; TX abort cleanup failed: " +
                                   abort_error +
                                   (released ? std::string()
                                             : "; TX release cleanup failed: " +
                                                   cleanup_error));
            if (!released)
                return enter_fault(primary + "; TX release cleanup failed: " +
                                   cleanup_error);

            return enter_fault(
                primary + "; TX was emergency-aborted and released; RX was not reacquired");
        }
        if (!call_bool(&tx_transition_ops::release_tx, "release TX", error))
            return enter_fault("release TX failed; hardware ownership is uncertain: " + error);

        const tx_transition_ops::acquire_result rx_acquire =
            call_acquire(&tx_transition_ops::acquire_rx, "acquire RX", error);
        if (rx_acquire != tx_transition_ops::acquire_result::acquired)
            return enter_fault("acquire RX failed after TX release; RX ownership is uncertain: " + error);

        if (!call_bool(&tx_transition_ops::start_rx, "start RX", error))
            return enter_fault("start RX failed after TX release: " + error);

        d_state = state::rx;
        d_owner = no_owner;
        return true;
    }

private:
    typedef bool (tx_transition_ops::*bool_operation)(std::string &);
    typedef tx_transition_ops::acquire_result
        (tx_transition_ops::*acquire_operation)(std::string &);

    bool call_bool(bool_operation operation,
                   const char *operation_name,
                   std::string &error)
    {
        error.clear();
        try
        {
            if ((d_ops.*operation)(error))
                return true;
            if (error.empty())
                error = std::string(operation_name) + " returned failure";
            return false;
        }
        catch (const std::exception &exception)
        {
            error = std::string(operation_name) + " threw: " + exception.what();
            return false;
        }
        catch (...)
        {
            error = std::string(operation_name) + " threw a non-standard exception";
            return false;
        }
    }

    tx_transition_ops::acquire_result call_acquire(
        acquire_operation operation,
        const char *operation_name,
        std::string &error)
    {
        error.clear();
        try
        {
            const tx_transition_ops::acquire_result result =
                (d_ops.*operation)(error);
            switch (result)
            {
            case tx_transition_ops::acquire_result::acquired:
                return result;
            case tx_transition_ops::acquire_result::not_acquired:
                if (error.empty())
                    error = std::string(operation_name) + " did not acquire ownership";
                return result;
            case tx_transition_ops::acquire_result::uncertain:
                if (error.empty())
                    error = std::string(operation_name) + " returned uncertain ownership";
                return result;
            }
            error = std::string(operation_name) + " returned an invalid acquisition result";
            return tx_transition_ops::acquire_result::uncertain;
        }
        catch (const std::exception &exception)
        {
            error = std::string(operation_name) + " threw: " + exception.what();
            return tx_transition_ops::acquire_result::uncertain;
        }
        catch (...)
        {
            error = std::string(operation_name) + " threw a non-standard exception";
            return tx_transition_ops::acquire_result::uncertain;
        }
    }

    bool recover_rx(const std::string &primary)
    {
        std::string error;
        const tx_transition_ops::acquire_result rx_acquire =
            call_acquire(&tx_transition_ops::acquire_rx, "reacquire RX", error);
        if (rx_acquire != tx_transition_ops::acquire_result::acquired)
            return enter_fault(primary + "; RX reacquire failed or is uncertain: " + error);
        if (!call_bool(&tx_transition_ops::start_rx, "restart RX", error))
            return enter_fault(primary + "; RX restart failed: " + error);

        d_error = primary;
        d_state = state::rx;
        d_owner = no_owner;
        return false;
    }

    bool reject(const std::string &error)
    {
        d_error = error;
        return false;
    }

    bool enter_fault(const std::string &error)
    {
        d_error = error;
        d_state = state::fault;
        return false;
    }

    tx_transition_ops &d_ops;
    state d_state;
    owner_id d_owner;
    std::string d_error;
};

#endif // TX_TRANSITION_H
