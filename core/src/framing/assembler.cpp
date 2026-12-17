// Receive-side reassembly (frame.md section 8).
// Each body copy is decoded on its own first; if its CRC fails, its soft values are added to the
// per-(msgId, seq) accumulator (clamped to +-kSoftClamp) and the sum is decoded (chase combining).
#include "codec/codec.hpp"
#include "framing/body.hpp"
#include "framing/framing.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <utility>

namespace wt::framing {
namespace {

constexpr std::size_t kMaxInFlight = 4;
constexpr std::uint8_t kMaxPasses = 8; // repeats 1..8 -> pass 0..7
constexpr float kSoftClamp = 8.0f;
constexpr std::uint64_t kCompletedHoldSamples = 60ULL * static_cast<std::uint64_t>(kSampleRate);

// Per-(msgId, seq) state.
struct FrameSlot {
    bool good = false;
    std::vector<std::uint8_t> payload;
    std::vector<float> accumulator; // sum of failed copies' soft values (frame.md 8.2)
};

struct MessageState {
    std::uint8_t msgId = 0;
    std::uint8_t total = 0;
    std::size_t goodCount = 0;
    std::vector<FrameSlot> slots;
};

struct Completed {
    std::uint8_t msgId = 0;
    std::uint64_t at = 0; // sample clock when it completed
};

RxEvent frameEvent(RxEvent::Kind kind, const FrameHeader& h) {
    return RxEvent{kind, static_cast<int>(h.seq), static_cast<int>(h.total), {}};
}

std::vector<std::uint8_t> concatenate(const MessageState& m) {
    std::vector<std::uint8_t> out;
    for (const FrameSlot& slot : m.slots) {
        out.insert(out.end(), slot.payload.begin(), slot.payload.end());
    }
    return out;
}

} // namespace

struct Assembler::Impl {
    std::deque<MessageState> inFlight; // oldest first
    std::vector<Completed> completed;
    std::uint64_t clock = 0;
    bool combining = true;

    bool isCompleted(std::uint8_t msgId) const {
        return std::any_of(completed.begin(), completed.end(),
                           [msgId](const Completed& c) { return c.msgId == msgId; });
    }

    MessageState& stateFor(const FrameHeader& h) {
        auto it = std::find_if(inFlight.begin(), inFlight.end(),
                               [&h](const MessageState& m) { return m.msgId == h.msgId; });
        if (it != inFlight.end() && it->total == h.total) {
            return *it;
        }
        if (it != inFlight.end()) { // same msgId but different total: a new message reusing the id
            inFlight.erase(it);
        }
        if (inFlight.size() >= kMaxInFlight) {
            inFlight.pop_front();
        }
        inFlight.push_back(MessageState{h.msgId, h.total, 0, std::vector<FrameSlot>(h.total)});
        return inFlight.back();
    }

    // soft is descrambled (codeword domain), so copies from different passes add up directly.
    static std::optional<std::vector<std::uint8_t>> decodeSlot(const FrameHeader& h,
                                                               std::span<const float> soft) {
        const auto body =
            codec::decodeDescrambled(soft, static_cast<std::size_t>(h.payloadLen) + kBodyCrcBytes);
        if (!body) {
            return std::nullopt;
        }
        return verifyBody(h, *body);
    }

    void complete(const MessageState& m, std::vector<RxEvent>& events) {
        events.push_back(
            RxEvent{RxEvent::Kind::MessageComplete, -1, static_cast<int>(m.total), concatenate(m)});
        completed.push_back(Completed{m.msgId, clock});
        const std::uint8_t id = m.msgId;
        std::erase_if(inFlight, [id](const MessageState& s) { return s.msgId == id; });
    }

    std::vector<RxEvent> onBody(const FrameHeader& h, std::span<const float> soft) {
        std::vector<RxEvent> events;
        if (h.seq >= h.total) { // headers from parseHeader never do this; guard direct callers
            events.push_back(frameEvent(RxEvent::Kind::FrameBad, h));
            return events;
        }
        if (isCompleted(h.msgId)) {
            return events;
        }
        MessageState& m = stateFor(h);
        FrameSlot& slot = m.slots[h.seq];
        if (slot.good) {
            return events;
        }
        std::vector<float> plain(soft.begin(), soft.end());
        codec::descramble(plain, h.pass);
        auto payload = decodeSlot(h, plain);
        if (!payload && combining) {
            payload = decodeSlot(h, accumulate(slot, plain));
        }
        if (!payload) {
            events.push_back(frameEvent(RxEvent::Kind::FrameBad, h));
            return events;
        }
        slot.good = true;
        slot.payload = std::move(*payload);
        ++m.goodCount;
        events.push_back(frameEvent(RxEvent::Kind::FrameOk, h));
        if (m.goodCount == m.total) {
            complete(m, events);
        }
        return events;
    }

    static std::span<const float> accumulate(FrameSlot& slot, std::span<const float> soft) {
        if (slot.accumulator.size() != soft.size()) {
            slot.accumulator.assign(soft.size(), 0.0f); // different length => different header; restart
        }
        for (std::size_t i = 0; i < soft.size(); ++i) {
            slot.accumulator[i] = std::clamp(slot.accumulator[i] + soft[i], -kSoftClamp, kSoftClamp);
        }
        return slot.accumulator;
    }

    void advance(std::size_t samples) {
        clock += samples;
        const std::uint64_t now = clock;
        std::erase_if(completed, [now](const Completed& c) { return now - c.at >= kCompletedHoldSamples; });
    }
};

Assembler::Assembler() : impl_(std::make_unique<Impl>()) {}
Assembler::~Assembler() = default;
Assembler::Assembler(Assembler&&) noexcept = default;
Assembler& Assembler::operator=(Assembler&&) noexcept = default;

// The header is scrambled with its own pass index (D-021), which is unknown until it is decoded:
// try every pass and accept the one whose CRC passes and whose pass byte matches.
std::optional<FrameHeader> Assembler::onHeader(std::span<const float> soft) {
    for (std::uint8_t pass = 0; pass < kMaxPasses; ++pass) {
        const auto bytes = codec::decodeBlock(soft, kHeaderBytes, pass);
        if (!bytes) {
            return std::nullopt;
        }
        const auto h = parseHeader(*bytes);
        if (h && h->pass == pass) {
            return h;
        }
    }
    return std::nullopt;
}

std::vector<RxEvent> Assembler::onBody(const FrameHeader& h, std::span<const float> soft) {
    return impl_->onBody(h, soft);
}

void Assembler::advance(std::size_t samples) {
    impl_->advance(samples);
}

void Assembler::reset() {
    const bool combining = impl_->combining;
    *impl_ = Impl{};
    impl_->combining = combining;
}

void Assembler::setSoftCombining(bool enabled) {
    impl_->combining = enabled;
}

} // namespace wt::framing
