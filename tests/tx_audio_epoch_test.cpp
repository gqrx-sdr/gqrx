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
#include "dsp/tx_audio_epoch.h"
#include "test_check.h"

#include <gnuradio/blocks/vector_sink.h>
#include <gnuradio/blocks/vector_source.h>
#include <gnuradio/top_block.h>

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{

void test_validation()
{
    bool threw = false;
    try
    {
        (void)make_tx_audio_epoch_state(0U, 0U);
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);

    threw = false;
    try
    {
        (void)make_tx_audio_epoch_state(4U, 5U);
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);

    threw = false;
    try
    {
        (void)make_tx_audio_ingress(tx_audio_epoch_state_sptr());
    }
    catch (const std::invalid_argument &)
    {
        threw = true;
    }
    TEST_CHECK(threw);
}

void test_prefill_and_underflow()
{
    auto state = make_tx_audio_epoch_state(8U, 3U);
    const float first[] = {1.0f, 2.0f};
    TEST_CHECK(state->push(first, 2U) == 2U);

    float out[4] = {};
    TEST_CHECK(state->produce(out, 2U) == 2U);
    TEST_CHECK(out[0] == 0.0f && out[1] == 0.0f);

    const auto before = state->snapshot();
    TEST_CHECK(before.queued_samples == 2U);
    TEST_CHECK(!before.prefill_reached);
    TEST_CHECK(before.underflow_silence_samples == 2U);

    const float third[] = {3.0f};
    TEST_CHECK(state->push(third, 1U) == 1U);
    TEST_CHECK(state->produce(out, 4U) == 4U);
    TEST_CHECK(out[0] == 1.0f);
    TEST_CHECK(out[1] == 2.0f);
    TEST_CHECK(out[2] == 3.0f);
    TEST_CHECK(out[3] == 0.0f);

    const auto after = state->snapshot();
    TEST_CHECK(after.prefill_reached);
    TEST_CHECK(after.underflow_silence_samples == 3U);
}

void test_prefill_wait_contract()
{
    auto state = make_tx_audio_epoch_state(8U, 3U);
    TEST_CHECK(!state->wait_for_prefill(std::chrono::milliseconds(0)));

    const float two[] = {1.0f, 2.0f};
    TEST_CHECK(state->push(two, 2U) == 2U);
    TEST_CHECK(!state->wait_for_prefill(std::chrono::milliseconds(0)));

    const float one[] = {3.0f};
    TEST_CHECK(state->push(one, 1U) == 1U);
    TEST_CHECK(state->wait_for_prefill(std::chrono::milliseconds(0)));
    TEST_CHECK(state->snapshot().prefill_reached);

    auto released_early = make_tx_audio_epoch_state(8U, 3U);
    TEST_CHECK(released_early->push(two, 2U) == 2U);
    TEST_CHECK(released_early->request_drain(1U));
    TEST_CHECK(!released_early->wait_for_prefill(std::chrono::milliseconds(0)));

    auto immediate = make_tx_audio_epoch_state(8U, 0U);
    TEST_CHECK(immediate->wait_for_prefill(std::chrono::milliseconds(0)));
}

void test_bounded_latency_drops_oldest()
{
    auto state = make_tx_audio_epoch_state(4U, 0U);
    const float input[] = {
        1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f
    };
    TEST_CHECK(state->push(input, 6U) == 6U);

    const auto stats = state->snapshot();
    TEST_CHECK(stats.queued_samples == 4U);
    TEST_CHECK(stats.peak_queued_samples == 4U);
    TEST_CHECK(stats.dropped_overflow_samples == 2U);

    float out[4] = {};
    TEST_CHECK(state->produce(out, 4U) == 4U);
    TEST_CHECK(out[0] == 3.0f);
    TEST_CHECK(out[1] == 4.0f);
    TEST_CHECK(out[2] == 5.0f);
    TEST_CHECK(out[3] == 6.0f);
}

void test_release_preserves_captured_payload_then_exact_tail()
{
    auto state = make_tx_audio_epoch_state(16U, 0U);
    const float payload[] = {1.0f, 2.0f, 3.0f};
    const float late[] = {9.0f, 9.0f};

    TEST_CHECK(state->push(payload, 3U) == 3U);
    TEST_CHECK(state->request_drain(2U));
    TEST_CHECK(state->request_drain(99U));
    TEST_CHECK(state->push(late, 2U) == 0U);

    const auto releasing = state->snapshot();
    TEST_CHECK(releasing.payload_samples_at_release == 3U);
    TEST_CHECK(releasing.tail_samples_remaining == 2U);
    TEST_CHECK(releasing.ignored_after_release_samples == 2U);

    float out[8] = {};
    TEST_CHECK(state->produce(out, 8U) == 5U);
    TEST_CHECK(out[0] == 1.0f);
    TEST_CHECK(out[1] == 2.0f);
    TEST_CHECK(out[2] == 3.0f);
    TEST_CHECK(out[3] == 0.0f);
    TEST_CHECK(out[4] == 0.0f);
    TEST_CHECK(state->current_phase() ==
               tx_audio_epoch_state::phase::drained);
    TEST_CHECK(state->wait_for_drain(std::chrono::milliseconds(0)));
    TEST_CHECK(state->produce(out, 8U) == 0U);
}

void test_fresh_epoch_has_no_stale_samples()
{
    auto first = make_tx_audio_epoch_state(8U, 0U);
    const float old_payload[] = {7.0f, 8.0f};
    TEST_CHECK(first->push(old_payload, 2U) == 2U);
    TEST_CHECK(first->request_drain(1U));

    float first_out[4] = {};
    TEST_CHECK(first->produce(first_out, 4U) == 3U);
    TEST_CHECK(first_out[0] == 7.0f);
    TEST_CHECK(first_out[1] == 8.0f);
    TEST_CHECK(first_out[2] == 0.0f);

    auto second = make_tx_audio_epoch_state(8U, 0U);
    float second_out[2] = {99.0f, 99.0f};
    TEST_CHECK(second->produce(second_out, 2U) == 2U);
    TEST_CHECK(second_out[0] == 0.0f);
    TEST_CHECK(second_out[1] == 0.0f);

    const float new_payload[] = {1.0f};
    TEST_CHECK(second->push(new_payload, 1U) == 1U);
    TEST_CHECK(second->produce(second_out, 1U) == 1U);
    TEST_CHECK(second_out[0] == 1.0f);
}

void test_ingress_block()
{
    const std::vector<float> samples = {1.0f, 2.0f, 3.0f, 4.0f};
    auto state = make_tx_audio_epoch_state(8U, 0U);
    auto top = gr::make_top_block("tx_audio_ingress_test");
    auto source = gr::blocks::vector_source_f::make(samples, false);
    auto ingress = make_tx_audio_ingress(state);

    top->connect(source, 0, ingress, 0);
    top->run();

    TEST_CHECK(state->snapshot().queued_samples == samples.size());
}

void test_source_scheduler_completion()
{
    auto state = make_tx_audio_epoch_state(8U, 0U);
    const float payload[] = {1.0f, 2.0f, 3.0f};
    TEST_CHECK(state->push(payload, 3U) == 3U);
    TEST_CHECK(state->request_drain(2U));

    auto top = gr::make_top_block("tx_audio_source_test");
    auto source = make_tx_audio_source(state);
    auto sink = gr::blocks::vector_sink_f::make();

    top->connect(source, 0, sink, 0);
    top->run();

    const std::vector<float> result = sink->data();
    TEST_CHECK(result.size() == 5U);
    TEST_CHECK(result[0] == 1.0f);
    TEST_CHECK(result[1] == 2.0f);
    TEST_CHECK(result[2] == 3.0f);
    TEST_CHECK(result[3] == 0.0f);
    TEST_CHECK(result[4] == 0.0f);
    TEST_CHECK(state->current_phase() ==
               tx_audio_epoch_state::phase::drained);
}

} // namespace

int main()
{
    test_validation();
    test_prefill_and_underflow();
    test_prefill_wait_contract();
    test_bounded_latency_drops_oldest();
    test_release_preserves_captured_payload_then_exact_tail();
    test_fresh_epoch_has_no_stale_samples();
    test_ingress_block();
    test_source_scheduler_completion();
    std::cout << "tx audio epoch tests: PASS\n";
    return 0;
}
