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
#ifndef TX_SINK_SESSION_H
#define TX_SINK_SESSION_H

#include "applications/gqrx/tx_settings.h"

#include <gnuradio/basic_block.h>

#include <memory>
#include <string>

/**
 * Minimal control surface needed to configure one already-open TX device.
 *
 * Keeping hardware calls behind this interface lets the acquisition policy be
 * tested without an SDR while the production adapter still uses gr-osmosdr.
 */
class tx_sink_device
{
public:
    virtual ~tx_sink_device() {}

    /** Connectable GNU Radio sink block owned by this device session. */
    virtual gr::basic_block_sptr graph_block() const = 0;

    virtual double set_sample_rate(double rate) = 0;
    virtual bool frequency_supported(double frequency_hz,
                                     double &tolerance_hz,
                                     std::string &error) = 0;
    virtual double set_center_frequency(double frequency_hz) = 0;
    virtual bool set_manual_gain(std::string &error) = 0;
    virtual bool gain_limits(double &minimum_db,
                             double &maximum_db,
                             double &readback_tolerance_db,
                             std::string &error) = 0;
    virtual double set_gain(double gain_db) = 0;
};

class tx_sink_factory
{
public:
    enum class open_result {
        opened,
        not_opened,
        uncertain
    };

    virtual ~tx_sink_factory() {}

    /**
     * Open exactly the explicit normalized descriptor supplied by the caller.
     *
     * not_opened is allowed only when the implementation can guarantee that no
     * hardware ownership was acquired. uncertain means an open may have taken
     * ownership or caused a device-side effect before failing.
     */
    virtual open_result open(const std::string &descriptor,
                             std::unique_ptr<tx_sink_device> &device,
                             std::string &error) = 0;
};

/** Create the production gr-osmosdr-backed TX device factory. */
std::unique_ptr<tx_sink_factory> make_osmosdr_tx_sink_factory();

class tx_sink_session
{
public:
    enum class acquire_result {
        acquired,
        not_acquired,
        uncertain
    };

    struct applied_configuration {
        double sample_rate = 0.0;
        double frequency_hz = 0.0;
        double gain_db = 0.0;
    };

    explicit tx_sink_session(tx_sink_factory &factory);

    acquire_result acquire(const std::string &rx_descriptor,
                           const tx_settings &settings,
                           std::string &error);

    void release();

    bool owns_device() const;
    gr::basic_block_sptr graph_block() const;
    const std::string &descriptor() const;
    const applied_configuration &applied() const;

private:
    acquire_result fail_after_open(const std::string &message,
                                   std::string &error);

    tx_sink_factory &d_factory;
    std::unique_ptr<tx_sink_device> d_device;
    std::string d_descriptor;
    applied_configuration d_applied;
};

#endif // TX_SINK_SESSION_H
