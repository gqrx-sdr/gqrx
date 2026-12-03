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
#include "test_check.h"

#include <gnuradio/blocks/null_sink.h>
#include <gnuradio/gr_complex.h>

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

class fake_rx : public tx_rx_session
{
public:
    receiver::input_source_state state;
    bool running = true;
    bool owned = true;
    bool fail_snapshot = false;
    bool fail_stop = false;
    bool fail_release = false;
    bool throw_snapshot = false;
    bool throw_stop = false;
    bool throw_release = false;
    unsigned int snapshot_calls = 0U;
    unsigned int stop_calls = 0U;
    unsigned int release_calls = 0U;
    unsigned int restore_calls = 0U;
    unsigned int start_calls = 0U;
    tx_transition_ops::acquire_result restore_result =
        tx_transition_ops::acquire_result::acquired;
    std::function<void()> on_snapshot;

    fake_rx()
    {
        state.descriptor = "hackrf=abcdef";
        state.sample_rate = 96000.0;
        state.center_frequency = 145000000.0;
        state.frequency_correction = 0.0;
        state.automatic_gain = true;
        state.analog_bandwidth = 0.0;
        state.was_running = true;
        state.decimation = 1U;
        state.recording_iq = false;
    }

    bool snapshot(receiver::input_source_state &out,
                  std::string &error) override
    {
        ++snapshot_calls;
        if (on_snapshot)
            on_snapshot();
        if (throw_snapshot)
            throw std::runtime_error("fake RX snapshot exception");
        if (fail_snapshot)
        {
            error = "fake RX snapshot failed";
            return false;
        }
        if (!owned)
        {
            error = "fake RX not owned";
            return false;
        }
        state.was_running = running;
        out = state;
        error.clear();
        return true;
    }

    bool stop(std::string &error) override
    {
        ++stop_calls;
        if (throw_stop)
            throw std::runtime_error("fake RX stop exception");
        if (fail_stop)
        {
            error = "fake RX stop failed";
            return false;
        }
        running = false;
        error.clear();
        return true;
    }

    bool release(const receiver::input_source_state &,
                 std::string &error) override
    {
        ++release_calls;
        if (throw_release)
            throw std::runtime_error("fake RX release exception");
        if (fail_release)
        {
            error = "fake RX release failed";
            return false;
        }
        if (running)
        {
            error = "fake RX still running";
            return false;
        }
        owned = false;
        error.clear();
        return true;
    }

    tx_transition_ops::acquire_result restore(
        const receiver::input_source_state &,
        std::string &error) override
    {
        ++restore_calls;
        if (restore_result == tx_transition_ops::acquire_result::acquired)
        {
            owned = true;
            error.clear();
        }
        else
        {
            owned = false;
            error = "fake RX restore unavailable";
        }
        return restore_result;
    }

    bool start(std::string &error) override
    {
        ++start_calls;
        if (!owned)
        {
            error = "fake RX not owned";
            return false;
        }
        running = true;
        error.clear();
        return true;
    }
};

class fake_sink_device : public tx_sink_device
{
public:
    fake_sink_device()
        : block(gr::blocks::null_sink::make(sizeof(gr_complex)))
    {
    }

    gr::basic_block_sptr graph_block() const override { return block; }
    double set_sample_rate(double value) override { return value; }

    bool frequency_supported(double,
                             double &tolerance_hz,
                             std::string &error) override
    {
        tolerance_hz = 1.0;
        error.clear();
        return true;
    }

    double set_center_frequency(double value) override { return value; }

    bool set_manual_gain(std::string &error) override
    {
        error.clear();
        return true;
    }

    bool gain_limits(double &minimum_db,
                     double &maximum_db,
                     double &readback_tolerance_db,
                     std::string &error) override
    {
        minimum_db = 0.0;
        maximum_db = 40.0;
        readback_tolerance_db = 0.5;
        error.clear();
        return true;
    }

    double set_gain(double value) override { return value; }

private:
    gr::basic_block_sptr block;
};

class fake_sink_factory : public tx_sink_factory
{
public:
    open_result result = open_result::opened;
    unsigned int open_calls = 0U;
    std::function<void()> on_open;

    open_result open(const std::string &,
                     std::unique_ptr<tx_sink_device> &device,
                     std::string &error) override
    {
        ++open_calls;
        if (on_open)
            on_open();

        if (result == open_result::opened)
        {
            device.reset(new fake_sink_device());
            error.clear();
        }
        else
        {
            device.reset();
            error = result == open_result::not_opened
                ? "fake sink did not open"
                : "fake sink ownership uncertain";
        }
        return result;
    }
};

class fake_audio_feed : public tx_audio_feed
{
public:
    bool provide_prefill = true;
    bool accept_attach = true;
    bool attached = false;
    unsigned int attach_calls = 0U;
    unsigned int detach_calls = 0U;
    std::function<void()> on_attach;

    bool attach(const tx_audio_epoch_state_sptr &epoch,
                std::string &error) override
    {
        ++attach_calls;
        if (on_attach)
            on_attach();

        if (!accept_attach)
        {
            error = "fake audio attach rejected";
            return false;
        }

        attached = true;
        error.clear();
        if (provide_prefill)
        {
            std::vector<float> audio(128U, 0.25f);
            epoch->push(audio.data(), audio.size());
        }
        return true;
    }

    void detach() override
    {
        ++detach_calls;
        attached = false;
    }
};

tx_settings valid_settings()
{
    tx_settings value;
    value.modulation = tx_settings::mode::usb;
    value.frequency_hz = 145000000.0;
    value.sample_rate = 96000.0;
    value.audio_rate = 48000.0;
    value.mic_gain = 0.5;
    value.tx_gain = 0.25;
    return value;
}

tx_runtime::limits short_limits()
{
    tx_runtime::limits value;
    value.audio_capacity_samples = 256U;
    value.audio_prefill_samples = 32U;
    value.prefill_timeout_ms = 5U;
    return value;
}

void configure(tx_runtime &runtime)
{
    std::string error;
    TEST_CHECK(runtime.set_settings(valid_settings(), error));
    TEST_CHECK(runtime.set_limits(short_limits(), error));
}

void test_audio_preroll_attaches_before_sdr_handoff()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;

    bool attached_before_snapshot = false;
    bool snapshot_saw_preroll = false;
    bool sink_opened_after_preroll = false;
    audio.on_attach = [&]() {
        attached_before_snapshot =
            rx.snapshot_calls == 0U &&
            rx.stop_calls == 0U &&
            rx.release_calls == 0U &&
            factory.open_calls == 0U;
    };
    rx.on_snapshot = [&]() {
        snapshot_saw_preroll =
            audio.attached &&
            rx.stop_calls == 0U &&
            rx.release_calls == 0U &&
            factory.open_calls == 0U;
    };
    factory.on_open = [&]() {
        sink_opened_after_preroll =
            audio.attached &&
            rx.stop_calls == 1U &&
            rx.release_calls == 1U;
    };

    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(runtime.key(5U));
    TEST_CHECK(attached_before_snapshot);
    TEST_CHECK(snapshot_saw_preroll);
    TEST_CHECK(sink_opened_after_preroll);
    TEST_CHECK(audio.attach_calls == 1U);
    TEST_CHECK(audio.attached);

    TEST_CHECK(runtime.unkey(5U));
    TEST_CHECK(!audio.attached);
}

void test_audio_attach_failure_is_preflight_only()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    audio.accept_attach = false;

    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(!runtime.key(6U));
    TEST_CHECK(runtime.state() == tx_transition::state::rx);
    TEST_CHECK(runtime.owner() == tx_transition::no_owner);
    TEST_CHECK(audio.attach_calls == 1U);
    TEST_CHECK(!audio.attached);
    TEST_CHECK(rx.stop_calls == 0U);
    TEST_CHECK(rx.release_calls == 0U);
    TEST_CHECK(factory.open_calls == 0U);
    TEST_CHECK(rx.owned);
    TEST_CHECK(rx.running);
    TEST_CHECK(runtime.last_error().find("preflight") != std::string::npos);
}

void test_preroll_detaches_on_snapshot_failure()
{
    for (bool throw_snapshot : {false, true})
    {
        fake_rx rx;
        rx.fail_snapshot = !throw_snapshot;
        rx.throw_snapshot = throw_snapshot;
        fake_sink_factory factory;
        tx_sink_session sink(factory);
        fake_audio_feed audio;

        tx_runtime runtime(rx, sink, audio);
        configure(runtime);

        TEST_CHECK(!runtime.key(61U + (throw_snapshot ? 1U : 0U)));
        TEST_CHECK(runtime.state() == tx_transition::state::rx);
        TEST_CHECK(runtime.owner() == tx_transition::no_owner);
        TEST_CHECK(rx.snapshot_calls == 1U);
        TEST_CHECK(audio.attach_calls == 1U);
        TEST_CHECK(audio.detach_calls >= 1U);
        TEST_CHECK(!audio.attached);
        TEST_CHECK(factory.open_calls == 0U);
        TEST_CHECK(rx.stop_calls == 0U);
        TEST_CHECK(rx.release_calls == 0U);
        TEST_CHECK(rx.owned);
        TEST_CHECK(rx.running);
        TEST_CHECK(runtime.last_error().find("preflight") != std::string::npos);
    }
}

void test_preroll_detaches_on_pre_acquisition_rx_failure()
{
    {
        fake_rx rx;
        rx.fail_stop = true;
        fake_sink_factory factory;
        tx_sink_session sink(factory);
        fake_audio_feed audio;

        tx_runtime runtime(rx, sink, audio);
        configure(runtime);

        TEST_CHECK(!runtime.key(7U));
        TEST_CHECK(runtime.state() == tx_transition::state::fault);
        TEST_CHECK(audio.attach_calls == 1U);
        TEST_CHECK(audio.detach_calls >= 1U);
        TEST_CHECK(!audio.attached);
        TEST_CHECK(factory.open_calls == 0U);
        TEST_CHECK(rx.stop_calls == 1U);
        TEST_CHECK(rx.release_calls == 0U);
        TEST_CHECK(rx.owned);
        TEST_CHECK(rx.running);
    }

    {
        fake_rx rx;
        rx.fail_release = true;
        fake_sink_factory factory;
        tx_sink_session sink(factory);
        fake_audio_feed audio;

        tx_runtime runtime(rx, sink, audio);
        configure(runtime);

        TEST_CHECK(!runtime.key(8U));
        TEST_CHECK(runtime.state() == tx_transition::state::fault);
        TEST_CHECK(audio.attach_calls == 1U);
        TEST_CHECK(audio.detach_calls >= 1U);
        TEST_CHECK(!audio.attached);
        TEST_CHECK(factory.open_calls == 0U);
        TEST_CHECK(rx.stop_calls == 1U);
        TEST_CHECK(rx.release_calls == 1U);
        TEST_CHECK(rx.owned);
        TEST_CHECK(!rx.running);
    }
}

void test_preroll_detaches_on_pre_acquisition_rx_exception()
{
    {
        fake_rx rx;
        rx.throw_stop = true;
        fake_sink_factory factory;
        tx_sink_session sink(factory);
        fake_audio_feed audio;

        tx_runtime runtime(rx, sink, audio);
        configure(runtime);

        TEST_CHECK(!runtime.key(9U));
        TEST_CHECK(runtime.state() == tx_transition::state::fault);
        TEST_CHECK(runtime.last_error().find("stop RX threw") != std::string::npos);
        TEST_CHECK(audio.attach_calls == 1U);
        TEST_CHECK(audio.detach_calls >= 1U);
        TEST_CHECK(!audio.attached);
        TEST_CHECK(factory.open_calls == 0U);
        TEST_CHECK(rx.stop_calls == 1U);
        TEST_CHECK(rx.release_calls == 0U);
        TEST_CHECK(rx.owned);
        TEST_CHECK(rx.running);
    }

    {
        fake_rx rx;
        rx.throw_release = true;
        fake_sink_factory factory;
        tx_sink_session sink(factory);
        fake_audio_feed audio;

        tx_runtime runtime(rx, sink, audio);
        configure(runtime);

        TEST_CHECK(!runtime.key(10U));
        TEST_CHECK(runtime.state() == tx_transition::state::fault);
        TEST_CHECK(runtime.last_error().find("release RX threw") != std::string::npos);
        TEST_CHECK(audio.attach_calls == 1U);
        TEST_CHECK(audio.detach_calls >= 1U);
        TEST_CHECK(!audio.attached);
        TEST_CHECK(factory.open_calls == 0U);
        TEST_CHECK(rx.stop_calls == 1U);
        TEST_CHECK(rx.release_calls == 1U);
        TEST_CHECK(rx.owned);
        TEST_CHECK(!rx.running);
    }
}

void test_successful_key_unkey()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(runtime.key(7U));
    TEST_CHECK(runtime.state() == tx_transition::state::tx);
    TEST_CHECK(runtime.owner() == 7U);
    TEST_CHECK(!rx.owned);
    TEST_CHECK(!rx.running);
    TEST_CHECK(sink.owns_device());

    TEST_CHECK(runtime.unkey(7U));
    TEST_CHECK(runtime.state() == tx_transition::state::rx);
    TEST_CHECK(runtime.owner() == tx_transition::no_owner);
    TEST_CHECK(rx.owned);
    TEST_CHECK(rx.running);
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(rx.stop_calls == 1U);
    TEST_CHECK(rx.release_calls == 1U);
    TEST_CHECK(rx.restore_calls == 1U);
    TEST_CHECK(rx.start_calls == 1U);
}

void test_terminal_shutdown_releases_tx_before_audio_backend()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(runtime.key(71U));
    TEST_CHECK(runtime.state() == tx_transition::state::tx);
    TEST_CHECK(sink.owns_device());
    TEST_CHECK(audio.attached);
    TEST_CHECK(!rx.owned);

    std::string error;
    TEST_CHECK(runtime.shutdown_tx_resources(error));
    TEST_CHECK(error.empty());
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(!audio.attached);

    // This API is terminal by contract: it intentionally does not pretend RX
    // was restored or rewrite the transition controller's ownership state.
    TEST_CHECK(runtime.state() == tx_transition::state::tx);
    TEST_CHECK(runtime.owner() == 71U);
    TEST_CHECK(!rx.owned);
}

void test_prefill_timeout_recovers_rx()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    audio.provide_prefill = false;

    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(!runtime.key(9U));
    TEST_CHECK(runtime.state() == tx_transition::state::rx);
    TEST_CHECK(runtime.owner() == tx_transition::no_owner);
    TEST_CHECK(rx.owned);
    TEST_CHECK(rx.running);
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(runtime.last_error().find("prefill") != std::string::npos);
}

void test_unsupported_descriptor_is_preflight_only()
{
    fake_rx rx;
    rx.state.descriptor = "rtl=0";

    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(!runtime.key(11U));
    TEST_CHECK(runtime.state() == tx_transition::state::rx);
    TEST_CHECK(rx.stop_calls == 0U);
    TEST_CHECK(rx.release_calls == 0U);
    TEST_CHECK(rx.owned);
    TEST_CHECK(rx.running);
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(audio.attach_calls == 1U);
    TEST_CHECK(audio.detach_calls >= 1U);
    TEST_CHECK(!audio.attached);
}

void test_sink_not_opened_recovers_rx()
{
    fake_rx rx;
    fake_sink_factory factory;
    factory.result = tx_sink_factory::open_result::not_opened;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(!runtime.key(15U));
    TEST_CHECK(runtime.state() == tx_transition::state::rx);
    TEST_CHECK(runtime.owner() == tx_transition::no_owner);
    TEST_CHECK(rx.restore_calls == 1U);
    TEST_CHECK(rx.start_calls == 1U);
    TEST_CHECK(rx.owned);
    TEST_CHECK(rx.running);
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(audio.attach_calls == 1U);
    TEST_CHECK(!audio.attached);
}

void test_sink_uncertain_faults_closed()
{
    fake_rx rx;
    fake_sink_factory factory;
    factory.result = tx_sink_factory::open_result::uncertain;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(!runtime.key(17U));
    TEST_CHECK(runtime.state() == tx_transition::state::fault);
    TEST_CHECK(runtime.owner() == 17U);
    TEST_CHECK(!rx.owned);
    TEST_CHECK(!rx.running);
    TEST_CHECK(rx.restore_calls == 0U);
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(audio.attach_calls == 1U);
    TEST_CHECK(!audio.attached);
    TEST_CHECK(runtime.last_error().find("uncertain") != std::string::npos);
}

void test_rx_restore_unavailable_faults_closed()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(runtime.key(19U));
    rx.restore_result = tx_transition_ops::acquire_result::not_acquired;

    TEST_CHECK(!runtime.unkey(19U));
    TEST_CHECK(runtime.state() == tx_transition::state::fault);
    TEST_CHECK(runtime.owner() == 19U);
    TEST_CHECK(!rx.owned);
    TEST_CHECK(!rx.running);
    TEST_CHECK(!sink.owns_device());
    TEST_CHECK(rx.restore_calls == 1U);
    TEST_CHECK(runtime.last_error().find("acquire RX failed") !=
               std::string::npos);
}

void test_settings_locked_during_tx()
{
    fake_rx rx;
    fake_sink_factory factory;
    tx_sink_session sink(factory);
    fake_audio_feed audio;
    tx_runtime runtime(rx, sink, audio);
    configure(runtime);

    TEST_CHECK(runtime.key(13U));

    tx_settings changed = valid_settings();
    changed.frequency_hz += 1000.0;
    std::string error;
    TEST_CHECK(!runtime.set_settings(changed, error));
    TEST_CHECK(error.find("cannot change") != std::string::npos);

    tx_runtime::limits changed_limits = short_limits();
    changed_limits.audio_prefill_samples += 1U;
    TEST_CHECK(!runtime.set_limits(changed_limits, error));
    TEST_CHECK(error.find("cannot change") != std::string::npos);

    TEST_CHECK(runtime.unkey(13U));
    TEST_CHECK(runtime.set_settings(changed, error));
    TEST_CHECK(runtime.set_limits(changed_limits, error));
}

} // namespace

int main()
{
    test_audio_preroll_attaches_before_sdr_handoff();
    test_audio_attach_failure_is_preflight_only();
    test_preroll_detaches_on_snapshot_failure();
    test_preroll_detaches_on_pre_acquisition_rx_failure();
    test_preroll_detaches_on_pre_acquisition_rx_exception();
    test_successful_key_unkey();
    test_terminal_shutdown_releases_tx_before_audio_backend();
    test_prefill_timeout_recovers_rx();
    test_unsupported_descriptor_is_preflight_only();
    test_sink_not_opened_recovers_rx();
    test_sink_uncertain_faults_closed();
    test_rx_restore_unavailable_faults_closed();
    test_settings_locked_during_tx();
    return 0;
}
