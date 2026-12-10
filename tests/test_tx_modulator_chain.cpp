#include "tx_modulator_chain.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace gqrx::dsp;

int main() {
    // 1. Fail-closed lock for RX-only devices (RTL-SDR, Airspy, IQ file)
    auto rtl_caps = detect_tx_capabilities("rtl=0");
    assert(rtl_caps.tx_supported == false);

    TxModulatorCore core(48000.0);
    core.set_hardware_capabilities(rtl_caps);
    core.set_modulation(TxModulation::NFM);
    assert(core.set_ptt(true) == false);
    assert(core.is_ptt_active() == false);
    assert(core.handle_rigctl_command("T 1") == "RPRT -1\n");
    assert(core.handle_rigctl_command("t") == "0\n");

    // 2. HackRF / USRP / PlutoSDR detection & Hamlib rigctl PTT
    auto hackrf_caps = detect_tx_capabilities("hackrf=0");
    assert(hackrf_caps.tx_supported == true);
    assert(hackrf_caps.driver_name == "hackrf");

    auto pluto_caps = detect_tx_capabilities("plutosdr,uri=ip:192.168.2.1");
    assert(pluto_caps.tx_supported == true);

    core.set_hardware_capabilities(hackrf_caps);
    core.set_tx_gain_db(30.0);
    assert(core.tx_gain_db() == 30.0);
    assert(core.handle_rigctl_command("T 1") == "RPRT 0\n");
    assert(core.handle_rigctl_command("t") == "1\n");

    // 3. NFM constant-envelope modulation verification
    std::vector<float> tone(256, 0.5f);
    auto nfm_iq = core.process_audio_block(tone);
    assert(nfm_iq.size() == 256);
    for (const auto& s : nfm_iq) {
        float mag = std::hypot(s.i, s.q);
        assert(std::abs(mag - 1.0f) < 1e-4f);
    }

    // 4. AM modulation stays within safe [0, 1] envelope
    core.set_modulation(TxModulation::AM);
    auto am_iq = core.process_audio_block(tone);
    assert(am_iq[0].i > 0.5f && am_iq[0].i <= 1.0f);
    assert(am_iq[0].q == 0.0f);

    // 5. PTT off immediately zeroes IQ output
    assert(core.handle_rigctl_command("T 0") == "RPRT 0\n");
    auto silent_iq = core.process_audio_block(tone);
    assert(silent_iq[0].i == 0.0f && silent_iq[0].q == 0.0f);

    std::cout << "GQRX_1336_TX_TESTS: 5/5 PASS\n";
    return 0;
}
