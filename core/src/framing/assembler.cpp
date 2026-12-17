// Receive-side reassembly (frame.md section 8).
// T02 behaviour: the first CRC-valid copy of each (msgId, seq) wins. Soft combining (T03) slots in
// at FrameSlot: add an accumulator there and combine in Impl::decodeSlot.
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
constexpr std::uint64_t kCompletedHoldSamples = 60ULL * static_cast<std::uint64_t>(kSampleRate);

// Per-(msgId, seq) state.
struct FrameSlot {
    bool good = false;
    std::vector<std::uint8_t> payload;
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

    static std::optional<std::vector<std::uint8_t>> decodeSlot(const FrameHeader& h,
                                                               std::span<const float> soft) {
        const auto body = codec::decodeBlock(soft, static_cast<std::size_t>(h.payloadLen) + kBodyCrcBytes);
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
        auto payload = decodeSlot(h, soft);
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

std::optional<FrameHeader> Assembler::onHeader(std::span<const float> soft) {
    const auto bytes = codec::decodeBlock(soft, kHeaderBytes);
    if (!bytes) {
        return std::nullopt;
    }
    return parseHeader(*bytes);
}

std::vector<RxEvent> Assembler::onBody(const FrameHeader& h, std::span<const float> soft) {
    return impl_->onBody(h, soft);
}

void Assembler::advance(std::size_t samples) {
    impl_->advance(samples);
}

void Assembler::reset() {
    *impl_ = Impl{};
}

} // namespace wt::framing
