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
#include "applications/gqrx/tx_transition.h"
#include "applications/gqrx/tx_device_identity.h"
#include "applications/gqrx/tx_device_descriptor.h"
#include "applications/gqrx/tx_sink_session.h"

#include "test_check.h"

#include <gnuradio/blocks/null_sink.h>
#include <gnuradio/gr_complex.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

static void test_device_identity()
{
    using backend = tx_device_identity::backend;
    std::string reason;

    TEST_CHECK(tx_device_identity::classify({{"uhd", ""}, {"serial", "ABC123"}}, reason) == backend::uhd);
    TEST_CHECK(reason.empty());
    TEST_CHECK(tx_device_identity::classify({{"uhd", ""}, {"addr", "192.0.2.10"}}, reason) == backend::uhd);
    TEST_CHECK(tx_device_identity::classify(
        {{"uhd", ""}, {"serial", "ABC123"}, {"nchan", "1"}}, reason) == backend::uhd);
    TEST_CHECK(tx_device_identity::classify(
        {{"uhd", ""}, {"serial", "ABC123"}, {"nchan", "2"}}, reason) == backend::unsupported);
    TEST_CHECK(reason == "multi-channel UHD descriptors are not supported for TX");
    TEST_CHECK(tx_device_identity::classify({{"uhd", ""}}, reason) == backend::unsupported);

    TEST_CHECK(tx_device_identity::classify({{"hackrf", "a1b2c3"}}, reason) == backend::hackrf);
    TEST_CHECK(tx_device_identity::classify({{"hackrf", "0"}}, reason) == backend::unsupported);
    TEST_CHECK(tx_device_identity::classify({{"hackrf", "12345"}}, reason) == backend::unsupported);

    TEST_CHECK(tx_device_identity::classify(
        {{"soapy", "2"}, {"driver", "plutosdr"}, {"uri", "usb:1.2.3"}}, reason) == backend::soapy_pluto);
    TEST_CHECK(tx_device_identity::classify(
        {{"soapy", "0"}, {"driver", "PlutoSDR"}, {"hostname", "pluto.local"}}, reason) == backend::soapy_pluto);
    TEST_CHECK(tx_device_identity::classify(
        {{"soapy", "0"}, {"driver", "plutosdr"}, {"serial", "ABC"}}, reason) == backend::unsupported);
    TEST_CHECK(reason == "PlutoSDR has no backend-honored URI or hostname selector");
    TEST_CHECK(tx_device_identity::classify(
        {{"soapy", "0"}, {"driver", "plutosdr"}, {"hw_serial", "ABC"}}, reason) == backend::unsupported);
    TEST_CHECK(tx_device_identity::classify(
        {{"soapy", "0"}, {"driver", "plutosdr"}}, reason) == backend::unsupported);
    TEST_CHECK(tx_device_identity::classify(
        {{"soapy", "0"}, {"driver", "rtlsdr"}, {"serial", "1"}}, reason) == backend::unsupported);

    TEST_CHECK(tx_device_identity::classify({{"rtl", "0"}}, reason) == backend::unsupported);
    TEST_CHECK(tx_device_identity::classify({{"file", "capture.cfile"}}, reason) == backend::unsupported);
    TEST_CHECK(tx_device_identity::classify(
        {{"uhd", ""}, {"serial", "A"}, {"hackrf", "abcdef"}}, reason) == backend::unsupported);

    // Mixed source backends must fail closed even when only one marker is
    // TX-capable. gr-osmosdr otherwise accepts the recognizable backend and
    // can construct a transmitter unrelated to the active RX device.
    TEST_CHECK(tx_device_identity::classify(
        {{"rtl", "0"}, {"hackrf", "abcdef"}}, reason) == backend::unsupported);
    TEST_CHECK(reason == "device string contains multiple RX backend keys");

    TEST_CHECK(tx_device_identity::classify(
        {{"file", "capture.cfile"}, {"uhd", ""}, {"serial", "ABC123"}},
        reason) == backend::unsupported);
    TEST_CHECK(reason == "device string contains multiple RX backend keys");

    TEST_CHECK(tx_device_identity::classify(
        {{"airspy", "0"}, {"soapy", "0"}, {"driver", "plutosdr"},
         {"uri", "usb:1.2.3"}}, reason) == backend::unsupported);
    TEST_CHECK(reason == "device string contains multiple RX backend keys");

    TEST_CHECK(tx_device_identity::classify(
        {{"netsdr", "192.0.2.20"}, {"uhd", ""}, {"serial", "ABC123"}},
        reason) == backend::unsupported);
    TEST_CHECK(reason == "device string contains multiple RX backend keys");

    TEST_CHECK(tx_device_identity::classify({}, reason) == backend::unsupported);
    TEST_CHECK(reason == "device has no explicit RX backend");

    std::map<std::string, std::string> normalized;
    TEST_CHECK(tx_device_identity::normalize(
        {{"uhd", "0"}, {"serial", "ABC123"}, {"recv_frame_size", "8192"}, {"subdev", "A:0"}},
        normalized, reason) == backend::uhd);
    TEST_CHECK(normalized == (std::map<std::string, std::string>{
        {"serial", "ABC123"}, {"subdev", "A:0"}, {"uhd", ""}}));

    TEST_CHECK(tx_device_identity::normalize(
        {{"hackrf", "abcdef"}, {"buffers", "64"}}, normalized, reason) == backend::hackrf);
    TEST_CHECK(normalized == (std::map<std::string, std::string>{{"hackrf", "abcdef"}}));

    TEST_CHECK(tx_device_identity::normalize(
        {{"soapy", "7"}, {"driver", "PlutoSDR"}, {"uri", "usb:1.2.3"},
         {"hostname", "pluto.local"}, {"serial", "metadata-only"},
         {"hw_serial", "metadata-only"}, {"label", "PlutoSDR #7"},
         {"bufferLength", "32768"}},
        normalized, reason) == backend::soapy_pluto);
    TEST_CHECK(normalized == (std::map<std::string, std::string>{
        {"driver", "plutosdr"}, {"hostname", "pluto.local"}, {"soapy", ""}, {"uri", "usb:1.2.3"}}));

    TEST_CHECK(tx_device_identity::normalize({{"rtl", "0"}}, normalized, reason) == backend::unsupported);
    TEST_CHECK(normalized.empty());
}


static void test_device_descriptor()
{
    using backend = tx_device_identity::backend;
    std::string descriptor;
    std::string reason;
    backend selected = backend::unsupported;

    TEST_CHECK(tx_device_descriptor::normalize_for_tx(
        "uhd=0,serial=ABC123,recv_frame_size=8192",
        descriptor, selected, reason));
    TEST_CHECK(selected == backend::uhd);
    TEST_CHECK(descriptor == "serial=ABC123,uhd");
    TEST_CHECK(reason.empty());

    TEST_CHECK(tx_device_descriptor::normalize_for_tx(
        "uhd=0,serial=ABC123,subdev=A:0,nchan=1,recv_frame_size=8192",
        descriptor, selected, reason));
    TEST_CHECK(selected == backend::uhd);
    TEST_CHECK(descriptor == "serial=ABC123,subdev=A:0,uhd");

    TEST_CHECK(!tx_device_descriptor::normalize_for_tx(
        "uhd=0,serial=ABC123,subdev=A:0,nchan=2",
        descriptor, selected, reason));
    TEST_CHECK(descriptor.empty());
    TEST_CHECK(selected == backend::unsupported);
    TEST_CHECK(reason.find("multi-channel UHD") != std::string::npos);

    TEST_CHECK(tx_device_descriptor::normalize_for_tx(
        "uhd=0,serial='ABC 123',recv_frame_size=8192",
        descriptor, selected, reason));
    TEST_CHECK(selected == backend::uhd);
    TEST_CHECK(descriptor == "serial='ABC 123',uhd");

    TEST_CHECK(tx_device_descriptor::normalize_for_tx(
        "hackrf=abcdef,buffers=64",
        descriptor, selected, reason));
    TEST_CHECK(selected == backend::hackrf);
    TEST_CHECK(descriptor == "hackrf=abcdef");

    TEST_CHECK(tx_device_descriptor::normalize_for_tx(
        "soapy=7,driver=PlutoSDR,uri=usb:1.2.3,label='Pluto SDR',bufferLength=32768",
        descriptor, selected, reason));
    TEST_CHECK(selected == backend::soapy_pluto);
    TEST_CHECK(descriptor == "driver=plutosdr,soapy,uri=usb:1.2.3");

    for (const std::string &invalid : {
             std::string(),
             std::string("rtl=0"),
             std::string("hackrf=0"),
             std::string("soapy=0,driver=plutosdr"),
             std::string("soapy=0,driver=plutosdr,serial=ABC"),
             std::string("soapy=0,driver=plutosdr,hw_serial=ABC"),
             std::string("rtl=0,hackrf=abcdef"),
             std::string("file=capture.cfile,uhd=0,serial=ABC123")})
    {
        descriptor = "stale";
        selected = backend::uhd;
        TEST_CHECK(!tx_device_descriptor::normalize_for_tx(
            invalid, descriptor, selected, reason));
        TEST_CHECK(descriptor.empty());
        TEST_CHECK(selected == backend::unsupported);
        TEST_CHECK(!reason.empty());
    }
}

struct fake_ops : tx_transition_ops
{
    enum class op {
        none,
        prepare_tx,
        stop_rx,
        release_rx,
        acquire_tx,
        start_tx,
        stop_tx,
        abort_tx,
        release_tx,
        acquire_rx,
        start_rx
    };

    op fail_first = op::none;
    op fail_second = op::none;
    op throw_first = op::none;
    op throw_after_effect = op::none;
    op uncertain_first = op::none;

    bool rx_owned = true;
    bool tx_owned = false;
    bool rx_running = true;
    bool tx_running = false;
    std::vector<op> calls;

    bool allow(op value, std::string &error)
    {
        calls.push_back(value);
        if (throw_first == value)
        {
            throw_first = op::none;
            throw std::runtime_error("injected operation exception");
        }
        if (fail_first == value)
        {
            fail_first = op::none;
            error = "injected primary failure";
            return false;
        }
        if (fail_second == value)
        {
            fail_second = op::none;
            error = "injected secondary failure";
            return false;
        }
        return true;
    }

    bool prepare_tx(std::string &error) override
    {
        return allow(op::prepare_tx, error);
    }

    bool stop_rx(std::string &error) override
    {
        if (!allow(op::stop_rx, error))
            return false;
        rx_running = false;
        if (throw_after_effect == op::stop_rx)
        {
            throw_after_effect = op::none;
            throw std::runtime_error("injected post-effect exception");
        }
        return true;
    }

    bool release_rx(std::string &error) override
    {
        if (!allow(op::release_rx, error))
            return false;
        if (rx_running)
        {
            error = "RX running";
            return false;
        }
        rx_owned = false;
        if (throw_after_effect == op::release_rx)
        {
            throw_after_effect = op::none;
            throw std::runtime_error("injected post-effect exception");
        }
        return true;
    }

    acquire_result acquire_tx(std::string &error) override
    {
        if (!allow(op::acquire_tx, error))
            return acquire_result::not_acquired;
        if (rx_owned || tx_owned)
        {
            error = "ownership conflict";
            return acquire_result::not_acquired;
        }
        if (uncertain_first == op::acquire_tx)
        {
            uncertain_first = op::none;
            tx_owned = true;
            error = "injected uncertain TX acquisition";
            return acquire_result::uncertain;
        }
        tx_owned = true;
        return acquire_result::acquired;
    }

    bool start_tx(std::string &error) override
    {
        if (!allow(op::start_tx, error))
            return false;
        if (!tx_owned)
        {
            error = "no TX ownership";
            return false;
        }
        tx_running = true;
        if (throw_after_effect == op::start_tx)
        {
            throw_after_effect = op::none;
            throw std::runtime_error("injected post-effect exception");
        }
        return true;
    }

    bool stop_tx(std::string &error) override
    {
        if (!allow(op::stop_tx, error))
            return false;
        tx_running = false;
        if (throw_after_effect == op::stop_tx)
        {
            throw_after_effect = op::none;
            throw std::runtime_error("injected post-effect exception");
        }
        return true;
    }

    bool abort_tx(std::string &error) override
    {
        if (!allow(op::abort_tx, error))
            return false;
        tx_running = false;
        return true;
    }

    bool release_tx(std::string &error) override
    {
        if (!allow(op::release_tx, error))
            return false;
        if (tx_running)
        {
            error = "TX running";
            return false;
        }
        tx_owned = false;
        if (throw_after_effect == op::release_tx)
        {
            throw_after_effect = op::none;
            throw std::runtime_error("injected post-effect exception");
        }
        return true;
    }

    acquire_result acquire_rx(std::string &error) override
    {
        if (!allow(op::acquire_rx, error))
            return acquire_result::not_acquired;
        if (rx_owned || tx_owned)
        {
            error = "ownership conflict";
            return acquire_result::not_acquired;
        }
        if (uncertain_first == op::acquire_rx)
        {
            uncertain_first = op::none;
            rx_owned = true;
            error = "injected uncertain RX acquisition";
            return acquire_result::uncertain;
        }
        rx_owned = true;
        return acquire_result::acquired;
    }

    bool start_rx(std::string &error) override
    {
        if (!allow(op::start_rx, error))
            return false;
        if (!rx_owned)
        {
            error = "no RX ownership";
            return false;
        }
        rx_running = true;
        if (throw_after_effect == op::start_rx)
        {
            throw_after_effect = op::none;
            throw std::runtime_error("injected post-effect exception");
        }
        return true;
    }

    std::size_t count(op value) const
    {
        return static_cast<std::size_t>(std::count(calls.begin(), calls.end(), value));
    }
};

static void invariant(const fake_ops &operations)
{
    TEST_CHECK(!(operations.rx_owned && operations.tx_owned));
    TEST_CHECK(!(operations.rx_running && !operations.rx_owned));
    TEST_CHECK(!(operations.tx_running && !operations.tx_owned));
}

static void test_success_and_arbitration()
{
    fake_ops operations;
    tx_transition transition(operations);

    TEST_CHECK(transition.unkey(1));
    TEST_CHECK(transition.current_state() == tx_transition::state::rx);

    for (int i = 0; i < 1000; ++i)
    {
        TEST_CHECK(transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::tx);
        invariant(operations);
        TEST_CHECK(transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        invariant(operations);
    }

    TEST_CHECK(!transition.key(tx_transition::no_owner));
    TEST_CHECK(transition.owner() == tx_transition::no_owner);
    TEST_CHECK(transition.key(101));
    TEST_CHECK(transition.owner() == 101);
    TEST_CHECK(transition.key(101));
    TEST_CHECK(!transition.key(202));
    TEST_CHECK(!transition.unkey(202));
    TEST_CHECK(transition.current_state() == tx_transition::state::tx);
    TEST_CHECK(transition.owner() == 101);
    TEST_CHECK(transition.unkey(101));
    TEST_CHECK(transition.owner() == tx_transition::no_owner);
    TEST_CHECK(transition.unkey(101));
}

static void test_preflight_failures()
{
    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::prepare_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        TEST_CHECK(transition.owner() == tx_transition::no_owner);
        TEST_CHECK(operations.rx_owned && operations.rx_running);
        TEST_CHECK(!operations.tx_owned && !operations.tx_running);
        TEST_CHECK(operations.count(fake_ops::op::stop_rx) == 0U);
        TEST_CHECK(transition.last_error().find("preflight") != std::string::npos);
        invariant(operations);
    }

    {
        fake_ops operations;
        operations.throw_first = fake_ops::op::prepare_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        TEST_CHECK(transition.owner() == tx_transition::no_owner);
        TEST_CHECK(operations.rx_owned && operations.rx_running);
        TEST_CHECK(!operations.tx_owned && !operations.tx_running);
        TEST_CHECK(operations.count(fake_ops::op::stop_rx) == 0U);
        TEST_CHECK(transition.last_error().find("threw") != std::string::npos);
        invariant(operations);
    }
}

static void test_boolean_failures()
{
    for (auto failure : {fake_ops::op::stop_rx, fake_ops::op::release_rx})
    {
        fake_ops operations;
        operations.fail_first = failure;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        invariant(operations);
    }

    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::acquire_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        TEST_CHECK(transition.owner() == tx_transition::no_owner);
        TEST_CHECK(operations.rx_owned && operations.rx_running);
        TEST_CHECK(!operations.tx_owned && !operations.tx_running);
    }

    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::start_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        TEST_CHECK(transition.owner() == tx_transition::no_owner);
        TEST_CHECK(operations.rx_owned && operations.rx_running);
        TEST_CHECK(!operations.tx_owned && !operations.tx_running);
    }

    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::start_tx;
        operations.fail_second = fake_ops::op::release_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        invariant(operations);
    }

    {
        fake_ops operations;
        tx_transition transition(operations);
        TEST_CHECK(transition.key(1));
        operations.fail_first = fake_ops::op::stop_tx;
        TEST_CHECK(!transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(operations.count(fake_ops::op::abort_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::release_tx) == 1U);
        TEST_CHECK(!operations.tx_running);
        TEST_CHECK(!operations.tx_owned);
        TEST_CHECK(operations.count(fake_ops::op::acquire_rx) == 0U);
        TEST_CHECK(transition.last_error().find("emergency-aborted") != std::string::npos);
        invariant(operations);
    }

    {
        // If both the ordinary stop and emergency abort fail, do not claim
        // RF-off or attempt RX reacquisition. release_tx() is still attempted
        // as best-effort cleanup and must not erase the primary fault.
        fake_ops operations;
        tx_transition transition(operations);
        TEST_CHECK(transition.key(1));
        operations.fail_first = fake_ops::op::stop_tx;
        operations.fail_second = fake_ops::op::abort_tx;
        TEST_CHECK(!transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(operations.count(fake_ops::op::abort_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::release_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::acquire_rx) == 0U);
        TEST_CHECK(transition.last_error().find("abort cleanup failed") != std::string::npos);
        TEST_CHECK(operations.tx_owned);
        TEST_CHECK(operations.tx_running);
        invariant(operations);
    }

    {
        // A start failure occurs before RF is considered running, but an abort
        // failure still makes cleanup uncertain even when release succeeds.
        fake_ops operations;
        operations.fail_first = fake_ops::op::start_tx;
        operations.fail_second = fake_ops::op::abort_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(operations.count(fake_ops::op::abort_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::release_tx) == 1U);
        TEST_CHECK(!operations.tx_owned);
        TEST_CHECK(!operations.tx_running);
        TEST_CHECK(transition.last_error().find("abort during cleanup failed") != std::string::npos);
        invariant(operations);
    }

    for (auto recovery_failure : {fake_ops::op::acquire_rx, fake_ops::op::start_rx})
    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::acquire_tx;
        operations.fail_second = recovery_failure;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        invariant(operations);
    }

    for (auto failure : {fake_ops::op::stop_tx, fake_ops::op::release_tx,
                         fake_ops::op::acquire_rx, fake_ops::op::start_rx})
    {
        fake_ops operations;
        tx_transition transition(operations);
        TEST_CHECK(transition.key(1));
        operations.fail_first = failure;
        TEST_CHECK(!transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        invariant(operations);
    }
}

static void test_uncertain_acquisition()
{
    {
        fake_ops operations;
        operations.uncertain_first = fake_ops::op::acquire_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(operations.tx_owned);
        TEST_CHECK(operations.count(fake_ops::op::acquire_rx) == 0);
        invariant(operations);
    }

    {
        fake_ops operations;
        tx_transition transition(operations);
        TEST_CHECK(transition.key(1));
        operations.uncertain_first = fake_ops::op::acquire_rx;
        TEST_CHECK(!transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        invariant(operations);
    }
}

static void test_operation_exceptions()
{
    {
        fake_ops operations;
        operations.throw_first = fake_ops::op::prepare_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        TEST_CHECK(transition.owner() == tx_transition::no_owner);
        TEST_CHECK(operations.count(fake_ops::op::stop_rx) == 0U);
        TEST_CHECK(operations.count(fake_ops::op::release_rx) == 0U);
        TEST_CHECK(transition.last_error().find("preflight") != std::string::npos);
        TEST_CHECK(transition.last_error().find("threw") != std::string::npos);
        invariant(operations);
    }

    for (auto operation : {fake_ops::op::stop_rx,
                           fake_ops::op::release_rx,
                           fake_ops::op::acquire_tx})
    {
        fake_ops operations;
        operations.throw_first = operation;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(transition.last_error().find("threw") != std::string::npos);
        invariant(operations);
    }

    {
        fake_ops operations;
        operations.throw_after_effect = fake_ops::op::start_tx;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::rx);
        TEST_CHECK(transition.owner() == tx_transition::no_owner);
        // start_tx threw after setting tx_running, so scheduler/RF state is
        // uncertain. The safe cleanup primitive is abort_tx(), not the
        // ordinary finite-drain stop_tx() path.
        TEST_CHECK(operations.count(fake_ops::op::stop_tx) == 0U);
        TEST_CHECK(operations.count(fake_ops::op::abort_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::release_tx) == 1U);
        TEST_CHECK(operations.rx_owned && operations.rx_running);
        TEST_CHECK(!operations.tx_owned && !operations.tx_running);
        invariant(operations);
    }

    {
        fake_ops operations;
        tx_transition transition(operations);
        TEST_CHECK(transition.key(1));
        operations.fail_first = fake_ops::op::stop_tx;
        operations.throw_first = fake_ops::op::abort_tx;
        TEST_CHECK(!transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(operations.count(fake_ops::op::abort_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::release_tx) == 1U);
        TEST_CHECK(operations.count(fake_ops::op::acquire_rx) == 0U);
        TEST_CHECK(transition.last_error().find("abort TX cleanup threw") != std::string::npos);
        TEST_CHECK(operations.tx_owned);
        TEST_CHECK(operations.tx_running);
        invariant(operations);
    }

    // A failed start is cleaned with emergency abort + release. Inject
    // exceptions into the operations that are actually called on that path.
    for (auto cleanup_exception : {fake_ops::op::abort_tx, fake_ops::op::release_tx})
    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::start_tx;
        operations.throw_first = cleanup_exception;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(transition.last_error().find("threw") != std::string::npos);
        invariant(operations);
    }

    for (auto recovery_exception : {fake_ops::op::acquire_rx, fake_ops::op::start_rx})
    {
        fake_ops operations;
        operations.fail_first = fake_ops::op::acquire_tx;
        operations.throw_first = recovery_exception;
        tx_transition transition(operations);
        TEST_CHECK(!transition.key(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(transition.last_error().find("threw") != std::string::npos);
        invariant(operations);
    }

    for (auto operation : {fake_ops::op::stop_tx,
                           fake_ops::op::release_tx,
                           fake_ops::op::acquire_rx,
                           fake_ops::op::start_rx})
    {
        fake_ops operations;
        tx_transition transition(operations);
        TEST_CHECK(transition.key(1));
        operations.throw_first = operation;
        TEST_CHECK(!transition.unkey(1));
        TEST_CHECK(transition.current_state() == tx_transition::state::fault);
        TEST_CHECK(transition.owner() == 1);
        TEST_CHECK(transition.last_error().find("threw") != std::string::npos);
        invariant(operations);
    }
}


struct fake_sink_state
{
    enum class failure {
        none,
        sample_rate_throw,
        frequency_range,
        frequency_throw,
        manual_gain,
        gain_limits,
        gain_throw
    };

    failure fail = failure::none;
    double actual_sample_rate = 1920000.0;
    double actual_frequency = 144500000.0;
    double minimum_frequency_hz = 100000000.0;
    double maximum_frequency_hz = 200000000.0;
    double frequency_tolerance_hz = 10.0;
    double minimum_gain_db = -10.0;
    double maximum_gain_db = 40.0;
    double gain_tolerance_db = 0.5;
    double gain_readback_offset_db = 0.0;
    double applied_gain_db = 0.0;
    unsigned int open_calls = 0;
    unsigned int sample_rate_calls = 0;
    unsigned int frequency_range_calls = 0;
    unsigned int frequency_calls = 0;
    unsigned int manual_gain_calls = 0;
    unsigned int gain_limits_calls = 0;
    unsigned int gain_calls = 0;
    std::string opened_descriptor;
};

class fake_sink_device : public tx_sink_device
{
public:
    explicit fake_sink_device(fake_sink_state &state)
        : d_state(state),
          d_block(gr::blocks::null_sink::make(sizeof(gr_complex)))
    {
    }

    gr::basic_block_sptr graph_block() const override
    {
        return d_block;
    }

    double set_sample_rate(double) override
    {
        ++d_state.sample_rate_calls;
        if (d_state.fail == fake_sink_state::failure::sample_rate_throw)
            throw std::runtime_error("sample-rate failure");
        return d_state.actual_sample_rate;
    }

    bool frequency_supported(double frequency_hz,
                             double &tolerance_hz,
                             std::string &error) override
    {
        ++d_state.frequency_range_calls;
        if (d_state.fail == fake_sink_state::failure::frequency_range ||
            frequency_hz < d_state.minimum_frequency_hz ||
            frequency_hz > d_state.maximum_frequency_hz)
        {
            error = "frequency unsupported";
            return false;
        }
        tolerance_hz = d_state.frequency_tolerance_hz;
        error.clear();
        return true;
    }

    double set_center_frequency(double) override
    {
        ++d_state.frequency_calls;
        if (d_state.fail == fake_sink_state::failure::frequency_throw)
            throw std::runtime_error("frequency failure");
        return d_state.actual_frequency;
    }

    bool set_manual_gain(std::string &error) override
    {
        ++d_state.manual_gain_calls;
        if (d_state.fail == fake_sink_state::failure::manual_gain)
        {
            error = "manual gain unavailable";
            return false;
        }
        error.clear();
        return true;
    }

    bool gain_limits(double &minimum_db,
                     double &maximum_db,
                     double &readback_tolerance_db,
                     std::string &error) override
    {
        ++d_state.gain_limits_calls;
        if (d_state.fail == fake_sink_state::failure::gain_limits)
        {
            error = "gain limits unavailable";
            return false;
        }
        minimum_db = d_state.minimum_gain_db;
        maximum_db = d_state.maximum_gain_db;
        readback_tolerance_db = d_state.gain_tolerance_db;
        error.clear();
        return true;
    }

    double set_gain(double gain_db) override
    {
        ++d_state.gain_calls;
        if (d_state.fail == fake_sink_state::failure::gain_throw)
            throw std::runtime_error("gain failure");
        d_state.applied_gain_db =
            gain_db + d_state.gain_readback_offset_db;
        return d_state.applied_gain_db;
    }

private:
    fake_sink_state &d_state;
    gr::basic_block_sptr d_block;
};

class fake_sink_factory : public tx_sink_factory
{
public:
    explicit fake_sink_factory(fake_sink_state &state)
        : d_state(state)
    {
    }

    open_result result = open_result::opened;
    std::string open_error;
    bool throw_on_open = false;
    bool return_device_on_failure = false;

    open_result open(const std::string &descriptor,
                     std::unique_ptr<tx_sink_device> &device,
                     std::string &error) override
    {
        ++d_state.open_calls;
        d_state.opened_descriptor = descriptor;
        device.reset();

        if (throw_on_open)
            throw std::runtime_error("factory open exception");

        if (result != open_result::opened)
        {
            if (return_device_on_failure)
                device.reset(new fake_sink_device(d_state));
            error = open_error;
            return result;
        }

        device.reset(new fake_sink_device(d_state));
        error.clear();
        return open_result::opened;
    }

private:
    fake_sink_state &d_state;
};

static tx_settings valid_tx_settings()
{
    tx_settings settings;
    settings.modulation = tx_settings::mode::nfm;
    settings.frequency_hz = 144500000.0;
    settings.sample_rate = 2000000.0;
    settings.tx_gain = 0.25;
    return settings;
}

static void test_sink_session_success()
{
    fake_sink_state state;
    state.actual_sample_rate = 1920000.0;
    state.actual_frequency = 144500001.0;
    fake_sink_factory factory(state);
    tx_sink_session session(factory);
    std::string error;

    const auto result = session.acquire(
        "hackrf=abcdef,buffers=64",
        valid_tx_settings(),
        error);

    TEST_CHECK(result == tx_sink_session::acquire_result::acquired);
    TEST_CHECK(error.empty());
    TEST_CHECK(session.owns_device());
    TEST_CHECK(static_cast<bool>(session.graph_block()));
    TEST_CHECK(session.descriptor() == "hackrf=abcdef");
    TEST_CHECK(state.opened_descriptor == "hackrf=abcdef");
    TEST_CHECK(state.open_calls == 1U);
    TEST_CHECK(state.sample_rate_calls == 1U);
    TEST_CHECK(state.frequency_range_calls == 2U);
    TEST_CHECK(state.frequency_calls == 1U);
    TEST_CHECK(state.manual_gain_calls == 1U);
    TEST_CHECK(state.gain_limits_calls == 1U);
    TEST_CHECK(state.gain_calls == 1U);
    TEST_CHECK(std::abs(session.applied().sample_rate - 1920000.0) < 1.0e-9);
    TEST_CHECK(std::abs(session.applied().frequency_hz - 144500001.0) < 1.0e-9);
    TEST_CHECK(std::abs(session.applied().gain_db - 2.5) < 1.0e-9);
    TEST_CHECK(std::abs(state.applied_gain_db - 2.5) < 1.0e-9);

    // A second open while ownership is already held cannot be classified as
    // "not acquired": the session demonstrably owns a TX handle.
    TEST_CHECK(session.acquire(
        "hackrf=abcdef", valid_tx_settings(), error) ==
        tx_sink_session::acquire_result::uncertain);
    TEST_CHECK(state.open_calls == 1U);

    session.release();
    TEST_CHECK(!session.owns_device());
    TEST_CHECK(!session.graph_block());
    TEST_CHECK(session.descriptor().empty());
    TEST_CHECK(session.applied().sample_rate == 0.0);

    TEST_CHECK(session.acquire(
        "hackrf=abcdef", valid_tx_settings(), error) ==
        tx_sink_session::acquire_result::acquired);
    TEST_CHECK(state.open_calls == 2U);
    session.release();
}

static void test_sink_session_preopen_rejection()
{
    fake_sink_state state;
    fake_sink_factory factory(state);
    tx_sink_session session(factory);
    std::string error;

    TEST_CHECK(session.acquire(
        "rtl=0", valid_tx_settings(), error) ==
        tx_sink_session::acquire_result::not_acquired);
    TEST_CHECK(!error.empty());
    TEST_CHECK(state.open_calls == 0U);
    TEST_CHECK(!session.owns_device());

    tx_settings invalid = valid_tx_settings();
    invalid.sample_rate = 0.0;
    TEST_CHECK(session.acquire(
        "hackrf=abcdef", invalid, error) ==
        tx_sink_session::acquire_result::not_acquired);
    TEST_CHECK(!error.empty());
    TEST_CHECK(state.open_calls == 0U);
}

static void test_sink_session_open_results()
{
    {
        fake_sink_state state;
        fake_sink_factory factory(state);
        factory.result = tx_sink_factory::open_result::not_opened;
        factory.open_error = "device absent";
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::not_acquired);
        TEST_CHECK(error == "device absent");
        TEST_CHECK(!session.owns_device());
    }

    {
        fake_sink_state state;
        fake_sink_factory factory(state);
        factory.result = tx_sink_factory::open_result::uncertain;
        factory.open_error = "backend open failed after side effect";
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error == "backend open failed after side effect");
        TEST_CHECK(!session.owns_device());
    }
}

static void test_sink_session_factory_contract_failures()
{
    {
        fake_sink_state state;
        fake_sink_factory factory(state);
        factory.throw_on_open = true;
        tx_sink_session session(factory);
        std::string error;

        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("factory threw") != std::string::npos);
        TEST_CHECK(!session.owns_device());
    }

    {
        fake_sink_state state;
        fake_sink_factory factory(state);
        factory.result = tx_sink_factory::open_result::not_opened;
        factory.return_device_on_failure = true;
        factory.open_error = "contradictory factory result";
        tx_sink_session session(factory);
        std::string error;

        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(!session.owns_device());
        TEST_CHECK(session.descriptor().empty());
    }
}

static void test_sink_session_configuration_failures()
{
    for (auto failure : {
             fake_sink_state::failure::sample_rate_throw,
             fake_sink_state::failure::frequency_range,
             fake_sink_state::failure::frequency_throw,
             fake_sink_state::failure::manual_gain,
             fake_sink_state::failure::gain_limits,
             fake_sink_state::failure::gain_throw})
    {
        fake_sink_state state;
        state.fail = failure;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;

        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(!error.empty());
        TEST_CHECK(!session.owns_device());
        TEST_CHECK(session.descriptor().empty());
        TEST_CHECK(state.open_calls == 1U);
    }

    {
        fake_sink_state state;
        state.actual_sample_rate = 12000.0;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("actual TX sample rate") != std::string::npos);
        TEST_CHECK(!session.owns_device());
    }

    {
        fake_sink_state state;
        state.actual_frequency = 145000000.0;
        state.frequency_tolerance_hz = 10.0;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("frequency tolerance") != std::string::npos);
        TEST_CHECK(!session.owns_device());
        TEST_CHECK(state.frequency_range_calls == 2U);
        TEST_CHECK(state.frequency_calls == 1U);
        TEST_CHECK(state.manual_gain_calls == 0U);
    }

    {
        // A coarse tuning tolerance cannot legitimize a readback outside the
        // device's advertised frequency range.
        fake_sink_state state;
        state.actual_frequency = 205000000.0;
        state.frequency_tolerance_hz = 100000000.0;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("outside its advertised range") !=
                   std::string::npos);
        TEST_CHECK(!session.owns_device());
        TEST_CHECK(state.frequency_range_calls == 2U);
        TEST_CHECK(state.frequency_calls == 1U);
        TEST_CHECK(state.manual_gain_calls == 0U);
    }

    {
        fake_sink_state state;
        state.minimum_gain_db = 10.0;
        state.maximum_gain_db = -10.0;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("gain") != std::string::npos);
        TEST_CHECK(!session.owns_device());
    }

    {
        // A small quantization error within the advertised step is accepted.
        fake_sink_state state;
        state.gain_tolerance_db = 0.5;
        state.gain_readback_offset_db = 0.4;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::acquired);
        TEST_CHECK(error.empty());
        session.release();
    }

    {
        // An in-range but materially wrong readback is not safe: a backend
        // that ignored a low-gain request could otherwise transmit too hot.
        fake_sink_state state;
        state.gain_tolerance_db = 0.5;
        state.gain_readback_offset_db = 10.0;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("requested gain") != std::string::npos);
        TEST_CHECK(!session.owns_device());
    }

    {
        // A coarse gain step must not expand the hardware range itself.
        // With tx_gain=0.25 this requests 2.5 dB in a 0..10 dB range. A
        // 10 dB readback offset is within the synthetic +/-10 dB quantization
        // tolerance but produces 12.5 dB, which is still outside the range.
        fake_sink_state state;
        state.minimum_gain_db = 0.0;
        state.maximum_gain_db = 10.0;
        state.gain_tolerance_db = 10.0;
        state.gain_readback_offset_db = 10.0;
        fake_sink_factory factory(state);
        tx_sink_session session(factory);
        std::string error;
        TEST_CHECK(session.acquire(
            "hackrf=abcdef", valid_tx_settings(), error) ==
            tx_sink_session::acquire_result::uncertain);
        TEST_CHECK(error.find("advertised range") != std::string::npos);
        TEST_CHECK(!session.owns_device());
    }
}

int main()
{
    test_device_identity();
    test_device_descriptor();
    test_success_and_arbitration();
    test_preflight_failures();
    test_boolean_failures();
    test_uncertain_acquisition();
    test_operation_exceptions();
    test_sink_session_success();
    test_sink_session_preopen_rejection();
    test_sink_session_open_results();
    test_sink_session_factory_contract_failures();
    test_sink_session_configuration_failures();
    std::cout << "tx foundation tests: PASS\n";
    return 0;
}
