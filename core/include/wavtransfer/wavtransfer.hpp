// wavtransfer public API: the ONLY public header of the core library.
// Spec: docs/specs/architecture.md section 3.1. Changing this file needs a decision in STATE.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace wt {

inline constexpr int kSampleRate = 48000;
inline constexpr std::size_t kMaxMessageBytes = 255 * 64;

enum class Mode : std::uint8_t { Fast = 0, Robust = 1 };

struct TxConfig {
    Mode mode = Mode::Fast;
    int repeats = 3; // carousel passes, 1..8
};

// Bytes -> mono float samples at kSampleRate in [-1, 1].
// Throws std::invalid_argument for an empty/oversized message or an out-of-range config.
std::vector<float> encode(std::span<const std::uint8_t> message, const TxConfig& cfg = {});

// Exact on-air duration in seconds of encode() output for a message of n bytes.
double estimateDurationSeconds(std::size_t n, const TxConfig& cfg = {});

struct RxEvent {
    enum class Kind : std::uint8_t { SyncFound, FrameOk, FrameBad, MessageComplete };
    Kind kind = Kind::SyncFound;
    int seq = -1;                      // FrameOk/FrameBad: frame index, else -1
    int total = 0;                     // frames in the message, 0 if unknown
    std::vector<std::uint8_t> message; // only for MessageComplete
};

// Streaming receiver. Feed any-sized chunks of kSampleRate mono samples; collect events.
class Receiver {
public:
    Receiver();
    ~Receiver();
    Receiver(Receiver&&) noexcept;
    Receiver& operator=(Receiver&&) noexcept;
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    void push(std::span<const float> samples);
    std::vector<RxEvent> drain(); // returns and clears pending events
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wt
