#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace gqrx {
namespace dsp {

enum class TxModulation {
    OFF = 0,
    AM,
    NFM,
    USB,
    LSB
};

struct TxHardwareCapabilities {
    bool tx_supported = false;
    std::string driver_name;
    double min_tx_freq_hz = 0.0;
    double max_tx_freq_hz = 0.0;
    double max_tx_gain_db = 0.0;
};

/**
 * Fail-closed capability probe for SDR drivers supported by Gqrx (gr-osmosdr / SoapySDR).
 * Explicitly locks out RX-only devices (RTL-SDR, Airspy, FunCube, IQ file) from ever keying TX.
 */
inline TxHardwareCapabilities detect_tx_capabilities(const std::string& device_args) {
    std::string lower = device_args;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    TxHardwareCapabilities caps;
    if (lower.find("rtl=") != std::string::npos || lower.find("rtlsdr") != std::string::npos ||
        lower.find("airspy") != std::string::npos || lower.find("fcd") != std::string::npos ||
        lower.find("file=") != std::string::npos) {
        caps.tx_supported = false;
        caps.driver_name = "rx-only";
        return caps;
    }

    if (lower.find("uhd") != std::string::npos || lower.find("usrp") != std::string::npos) {
        caps.tx_supported = true;
        caps.driver_name = "uhd";
        caps.min_tx_freq_hz = 10e6;
        caps.max_tx_freq_hz = 6e9;
        caps.max_tx_gain_db = 89.0;
        return caps;
    }
    if (lower.find("hackrf") != std::string::npos) {
        caps.tx_supported = true;
        caps.driver_name = "hackrf";
        caps.min_tx_freq_hz = 1e6;
        caps.max_tx_freq_hz = 6e9;
        caps.max_tx_gain_db = 47.0;
        return caps;
    }
    if (lower.find("plutosdr") != std::string::npos || lower.find("pluto") != std::string::npos) {
        caps.tx_supported = true;
        caps.driver_name = "plutosdr";
        caps.min_tx_freq_hz = 325e6;
        caps.max_tx_freq_hz = 3.8e9;
        caps.max_tx_gain_db = 89.0;
        return caps;
    }
    if (lower.find("bladerf") != std::string::npos || lower.find("limesdr") != std::string::npos) {
        caps.tx_supported = true;
        caps.driver_name = (lower.find("bladerf") != std::string::npos) ? "bladerf" : "limesdr";
        caps.min_tx_freq_hz = 10e6;
        caps.max_tx_freq_hz = 3.8e9;
        caps.max_tx_gain_db = 60.0;
        return caps;
    }

    caps.tx_supported = false;
    caps.driver_name = "unknown-locked";
    return caps;
}

struct ComplexSample {
    float i;
    float q;
};

/**
 * Deterministic baseband TX modulator (AM / NFM / USB / LSB) + soft-clipper limiter
 * and Hamlib rigctl PTT state machine for gqrx-sdr/gqrx#1336.
 */
class TxModulatorCore {
public:
    explicit TxModulatorCore(double audio_sample_rate_hz = 48000.0)
        : sample_rate_hz_(audio_sample_rate_hz) {}

    void set_hardware_capabilities(const TxHardwareCapabilities& caps) {
        caps_ = caps;
        if (!caps_.tx_supported) {
            ptt_active_ = false;
        }
    }

    bool set_ptt(bool enable) {
        if (enable && (!caps_.tx_supported || mode_ == TxModulation::OFF)) {
            ptt_active_ = false;
            return false; // Fail-closed
        }
        ptt_active_ = enable;
        return true;
    }

    bool is_ptt_active() const { return ptt_active_; }

    void set_modulation(TxModulation mode) {
        mode_ = mode;
        if (mode_ == TxModulation::OFF) {
            ptt_active_ = false;
        }
    }

    TxModulation modulation() const { return mode_; }

    void set_mic_gain_linear(float gain) {
        mic_gain_ = std::clamp(gain, 0.0f, 4.0f);
    }

    void set_tx_gain_db(double gain_db) {
        tx_gain_db_ = std::clamp(gain_db, 0.0, caps_.max_tx_gain_db);
    }

    double tx_gain_db() const { return tx_gain_db_; }

    void set_nfm_max_deviation_hz(double dev_hz) {
        nfm_deviation_hz_ = std::clamp(dev_hz, 1000.0, 12500.0);
    }

    /**
     * Handles Hamlib rigctl PTT commands ('t' and 'T 0'/'T 1').
     */
    std::string handle_rigctl_command(const std::string& cmd_line) {
        if (cmd_line == "t") {
            return ptt_active_ ? "1\n" : "0\n";
        }
        if (cmd_line.rfind("T ", 0) == 0 && cmd_line.size() >= 3) {
            bool req = (cmd_line[2] == '1');
            return set_ptt(req) ? "RPRT 0\n" : "RPRT -1\n";
        }
        return "RPRT -4\n";
    }

    /**
     * Modulates a mono audio buffer into normalized complex IQ baseband samples [-1.0, 1.0].
     * Returns zeroed IQ if PTT is inactive.
     */
    std::vector<ComplexSample> process_audio_block(const std::vector<float>& mono_audio) {
        std::vector<ComplexSample> iq(mono_audio.size(), {0.0f, 0.0f});
        if (!ptt_active_ || !caps_.tx_supported || mode_ == TxModulation::OFF) {
            return iq;
        }

        constexpr double kTwoPi = 6.28318530717958647692;
        for (size_t idx = 0; idx < mono_audio.size(); ++idx) {
            float x = std::tanh(mono_audio[idx] * mic_gain_);

            if (mode_ == TxModulation::AM) {
                float env = 0.5f * (1.0f + 0.85f * x);
                iq[idx] = {env, 0.0f};
            } else if (mode_ == TxModulation::NFM) {
                fm_phase_ += kTwoPi * (nfm_deviation_hz_ * static_cast<double>(x)) / sample_rate_hz_;
                if (fm_phase_ > kTwoPi) fm_phase_ -= kTwoPi;
                if (fm_phase_ < -kTwoPi) fm_phase_ += kTwoPi;
                iq[idx] = {static_cast<float>(std::cos(fm_phase_)),
                           static_cast<float>(std::sin(fm_phase_))};
            } else if (mode_ == TxModulation::USB || mode_ == TxModulation::LSB) {
                float q_approx = x - prev_audio_;
                prev_audio_ = x;
                float sign = (mode_ == TxModulation::USB) ? 1.0f : -1.0f;
                iq[idx] = {x * 0.707f, sign * q_approx * 0.707f};
            }
        }
        return iq;
    }

private:
    double sample_rate_hz_;
    TxHardwareCapabilities caps_;
    TxModulation mode_ = TxModulation::OFF;
    bool ptt_active_ = false;
    float mic_gain_ = 1.0f;
    double tx_gain_db_ = 0.0;
    double nfm_deviation_hz_ = 2500.0;
    double fm_phase_ = 0.0;
    float prev_audio_ = 0.0f;
};

} // namespace dsp
} // namespace gqrx
