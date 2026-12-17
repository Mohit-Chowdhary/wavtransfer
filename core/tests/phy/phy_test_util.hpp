// Helpers shared by the phy tests: random bits, a light-noise channel, and a demodulator driver.
#pragma once

#include "phy/phy.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <random>
#include <vector>

namespace phytest {

struct FrameBits {
    wt::Mode mode = wt::Mode::Fast;
    std::vector<float> header;
    std::vector<float> body;
};

inline std::vector<float> randomBits(std::mt19937& rng, std::size_t n) {
    std::bernoulli_distribution coin(0.5);
    std::vector<float> bits(n);
    for (float& b : bits) {
        b = coin(rng) ? 1.0f : -1.0f;
    }
    return bits;
}

inline FrameBits randomFrame(std::mt19937& rng, wt::Mode mode, std::size_t bodyBits) {
    return FrameBits{mode, randomBits(rng, wt::phy::kHeaderCodedBits), randomBits(rng, bodyBits)};
}

inline std::vector<float> modulateFrames(const std::vector<FrameBits>& frames) {
    std::vector<wt::phy::TxFrame> tx;
    for (const FrameBits& f : frames) {
        tx.push_back(wt::phy::TxFrame{f.mode, f.header, f.body});
    }
    return wt::phy::modulate(tx);
}

// Prepends `offset` samples, scales by gain, adds white Gaussian noise of std dev sigma.
inline std::vector<float> channel(const std::vector<float>& tx, std::size_t offset, float gain, float sigma,
                                  std::mt19937& rng) {
    std::normal_distribution<float> noise(0.0f, 1.0f);
    std::vector<float> out(offset + tx.size());
    for (std::size_t i = 0; i < out.size(); ++i) {
        const float clean = i >= offset ? gain * tx[i - offset] : 0.0f;
        out[i] = clean + sigma * noise(rng);
    }
    return out;
}

struct RxLog {
    int syncs = 0;
    std::vector<std::vector<float>> headers;
    std::vector<std::vector<float>> bodies;
};

// Decides per received header: return false to reject it. headerIndex counts all headers.
using HeaderPolicy = std::function<bool(std::size_t headerIndex, wt::Mode& mode, std::size_t& bodyBits)>;

inline void drain(wt::phy::Demodulator& demod, RxLog& log, const HeaderPolicy& policy) {
    for (auto e = demod.poll(); e != wt::phy::Demodulator::Event::None; e = demod.poll()) {
        if (e == wt::phy::Demodulator::Event::Sync) {
            ++log.syncs;
        } else if (e == wt::phy::Demodulator::Event::HeaderReady) {
            log.headers.push_back(demod.takeSoftBits());
            wt::Mode mode = wt::Mode::Fast;
            std::size_t bits = 0;
            if (policy(log.headers.size() - 1, mode, bits)) {
                demod.acceptHeader(mode, bits);
            } else {
                demod.rejectHeader();
            }
        } else {
            log.bodies.push_back(demod.takeSoftBits());
        }
    }
}

// Pushes `audio` in chunks whose sizes come from nextChunk(), draining events after each push.
inline RxLog receive(const std::vector<float>& audio, const HeaderPolicy& policy,
                     const std::function<std::size_t()>& nextChunk) {
    wt::phy::Demodulator demod;
    RxLog log;
    std::size_t pos = 0;
    while (pos < audio.size()) {
        const std::size_t n = std::min(nextChunk(), audio.size() - pos);
        demod.push(std::span<const float>(audio).subspan(pos, n));
        pos += n;
        drain(demod, log, policy);
    }
    return log;
}

// Accepts every header with the body parameters of frames[i].
inline HeaderPolicy acceptAll(const std::vector<FrameBits>& frames) {
    return [&frames](std::size_t i, wt::Mode& mode, std::size_t& bits) {
        mode = frames[i].mode;
        bits = frames[i].body.size();
        return true;
    };
}

inline bool signsMatch(const std::vector<float>& soft, const std::vector<float>& bits) {
    if (soft.size() != bits.size()) {
        return false;
    }
    for (std::size_t i = 0; i < soft.size(); ++i) {
        if ((soft[i] > 0.0f) != (bits[i] > 0.0f)) {
            return false;
        }
    }
    return true;
}

} // namespace phytest
