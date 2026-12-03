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
#include "applications/gqrx/tx_audio_capture.h"
#include "test_check.h"

#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{

void route(const tx_audio_router_sptr &router,
           const std::vector<float> &samples)
{
    gr_vector_const_void_star inputs(1);
    inputs[0] = samples.data();
    gr_vector_void_star outputs;
    TEST_CHECK(router->work(static_cast<int>(samples.size()),
                            inputs,
                            outputs) ==
               static_cast<int>(samples.size()));
}

void test_router_epoch_isolation()
{
    const auto router = make_tx_audio_router();
    const auto first = make_tx_audio_epoch_state(64U, 8U);
    const auto second = make_tx_audio_epoch_state(64U, 8U);
    std::string error;

    TEST_CHECK(!router->attach(tx_audio_epoch_state_sptr(), error));
    TEST_CHECK(error.find("null") != std::string::npos);

    TEST_CHECK(router->attach(first, error));
    TEST_CHECK(!router->attach(second, error));
    TEST_CHECK(error.find("already") != std::string::npos);

    route(router, std::vector<float>(16U, 0.25f));
    const auto first_after_attach = first->snapshot();
    TEST_CHECK(first_after_attach.queued_samples == 16U);
    TEST_CHECK(first_after_attach.prefill_reached);

    router->detach();
    route(router, std::vector<float>(12U, 0.5f));
    const auto first_after_detach = first->snapshot();
    TEST_CHECK(first_after_detach.queued_samples == 16U);

    TEST_CHECK(router->attach(second, error));
    route(router, std::vector<float>(10U, -0.25f));
    const auto second_after_attach = second->snapshot();
    TEST_CHECK(second_after_attach.queued_samples == 10U);
    TEST_CHECK(second_after_attach.prefill_reached);

    TEST_CHECK(first->snapshot().queued_samples == 16U);
    router->detach();
}


void test_persistent_null_capture()
{
#if defined(__linux__)
    tx_audio_capture capture;
    std::string error;
    TEST_CHECK(capture.start("null", error));
    TEST_CHECK(capture.running());

    const auto epoch = make_tx_audio_epoch_state(4096U, 64U);
    TEST_CHECK(capture.attach(epoch, error));
    TEST_CHECK(epoch->wait_for_prefill(std::chrono::milliseconds(500)));

    const auto before_detach = epoch->snapshot();
    TEST_CHECK(before_detach.prefill_reached);
    TEST_CHECK(before_detach.queued_samples >= 64U);

    capture.detach();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const auto after_detach = epoch->snapshot();
    TEST_CHECK(after_detach.queued_samples == before_detach.queued_samples);

    TEST_CHECK(capture.stop(error));
    TEST_CHECK(!capture.running());
#endif
}

#if defined(__linux__)
class injected_failure_capture : public tx_audio_capture
{
public:
    int start_calls = 0;
    int stop_calls = 0;
    int wait_calls = 0;
    bool fail_next_stop = false;

protected:
    void start_graph() override
    {
        ++start_calls;
        if (start_calls == 1)
            throw std::runtime_error("synthetic capture start failure");
    }

    void stop_graph() override
    {
        ++stop_calls;
        if (stop_calls == 1 || fail_next_stop)
        {
            fail_next_stop = false;
            throw std::runtime_error("synthetic capture cleanup failure");
        }
    }

    void wait_graph() override
    {
        ++wait_calls;
    }
};

void test_failed_start_retains_graph_until_cleanup_retry()
{
    injected_failure_capture capture;
    std::string error;

    TEST_CHECK(!capture.start("null", error));
    TEST_CHECK(error.find("synthetic capture start failure") != std::string::npos);
    TEST_CHECK(error.find("synthetic capture cleanup failure") != std::string::npos);
    TEST_CHECK(!capture.running());
    TEST_CHECK(capture.start_calls == 1);
    TEST_CHECK(capture.stop_calls == 1);
    TEST_CHECK(capture.wait_calls == 0);

    const auto epoch = make_tx_audio_epoch_state(64U, 8U);
    TEST_CHECK(!capture.attach(epoch, error));
    TEST_CHECK(error.find("not running") != std::string::npos);

    // A new start must first retry cleanup of the retained uncertain graph.
    TEST_CHECK(capture.start("null", error));
    TEST_CHECK(capture.start_calls == 2);
    TEST_CHECK(capture.stop_calls == 2);
    TEST_CHECK(capture.wait_calls == 1);
    TEST_CHECK(capture.running());

    // A stop failure on an otherwise-running capture must immediately make
    // running() false. The next start must retry cleanup before reusing or
    // replacing the graph, even when the requested device string is unchanged.
    capture.fail_next_stop = true;
    TEST_CHECK(!capture.stop(error));
    TEST_CHECK(error.find("synthetic capture cleanup failure") != std::string::npos);
    TEST_CHECK(capture.stop_calls == 3);
    TEST_CHECK(capture.wait_calls == 1);
    TEST_CHECK(!capture.running());

    // Cleanup-pending is not a usable capture state even though the last
    // healthy epoch had previously set d_running.
    TEST_CHECK(!capture.attach(epoch, error));
    TEST_CHECK(error.find("not running") != std::string::npos);

    TEST_CHECK(capture.start("null", error));
    TEST_CHECK(capture.start_calls == 3);
    TEST_CHECK(capture.stop_calls == 4);
    TEST_CHECK(capture.wait_calls == 2);
    TEST_CHECK(capture.running());

    TEST_CHECK(capture.stop(error));
    TEST_CHECK(capture.stop_calls == 5);
    TEST_CHECK(capture.wait_calls == 3);
    TEST_CHECK(!capture.running());
}
#endif

void test_capture_requires_running_backend()
{
    tx_audio_capture capture;
    const auto epoch = make_tx_audio_epoch_state(64U, 8U);
    std::string error;
    TEST_CHECK(!capture.attach(epoch, error));
    TEST_CHECK(error.find("not running") != std::string::npos);
    TEST_CHECK(!capture.running());
}

} // namespace

int main()
{
    test_router_epoch_isolation();
    test_persistent_null_capture();
#if defined(__linux__)
    test_failed_start_retains_graph_until_cleanup_retry();
#endif
    test_capture_requires_running_backend();
    return 0;
}
