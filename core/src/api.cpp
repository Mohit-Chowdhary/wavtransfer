// Implements the public API by wiring framing (bytes <-> coded bits) and phy (bits <-> samples).
// Spec: docs/specs/architecture.md section 3.
#include "framing/framing.hpp"
#include "phy/params.hpp"
#include "phy/phy.hpp"
#include "wavtransfer/wavtransfer.hpp"

#include <algorithm>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>

namespace wt {
namespace {

static_assert(phy::kHeaderCodedBits == framing::kHeaderCodedBits, "phy/framing header size mismatch");

// Receiver feeds the demodulator in slices of this size so its buffering stays bounded
// no matter how large a single push() is.
constexpr std::size_t kPushSlice = 4096;

void validate(std::size_t n, const TxConfig& cfg) {
    if (n == 0 || n > kMaxMessageBytes) {
        throw std::invalid_argument("message must be 1.." + std::to_string(kMaxMessageBytes) + " bytes");
    }
    if (cfg.repeats < 1 || cfg.repeats > 8) {
        throw std::invalid_argument("repeats must be 1..8");
    }
    if (cfg.mode != Mode::Fast && cfg.mode != Mode::Robust) {
        throw std::invalid_argument("invalid mode");
    }
}

std::uint8_t randomMsgId() {
    std::random_device rd;
    return static_cast<std::uint8_t>(rd() & 0xFFu);
}

} // namespace

std::vector<float> encode(std::span<const std::uint8_t> message, const TxConfig& cfg) {
    validate(message.size(), cfg);
    const std::vector<framing::FrameTx> frames = framing::packetize(message, cfg, randomMsgId());

    std::vector<phy::TxFrame> txFrames;
    txFrames.reserve(frames.size());
    for (const framing::FrameTx& f : frames) {
        txFrames.push_back(phy::TxFrame{f.bodyMode, f.headerBits, f.bodyBits});
    }
    return phy::modulate(txFrames);
}

double estimateDurationSeconds(std::size_t n, const TxConfig& cfg) {
    validate(n, cfg);
    std::size_t samples = phy::transmissionOverheadSamples();
    const std::size_t total = (n + framing::kMaxPayload - 1) / framing::kMaxPayload;
    for (int pass = 0; pass < cfg.repeats; ++pass) {
        for (std::size_t seq = 0; seq < total; ++seq) {
            const std::size_t len = std::min(framing::kMaxPayload, n - seq * framing::kMaxPayload);
            samples += phy::frameSamples(cfg.mode, framing::bodyCodedBits(len));
        }
    }
    return static_cast<double>(samples) / static_cast<double>(kSampleRate);
}

struct Receiver::Impl {
    phy::Demodulator demod;
    framing::Assembler assembler;
    std::optional<framing::FrameHeader> pendingHeader;
    std::vector<RxEvent> events;

    void push(std::span<const float> samples) {
        for (std::size_t pos = 0; pos < samples.size(); pos += kPushSlice) {
            const std::span<const float> slice =
                samples.subspan(pos, std::min(kPushSlice, samples.size() - pos));
            assembler.advance(slice.size());
            demod.push(slice);
            pump();
        }
    }

    void pump() {
        for (;;) {
            switch (demod.poll()) {
            case phy::Demodulator::Event::None:
                return;
            case phy::Demodulator::Event::Sync:
                events.push_back(RxEvent{RxEvent::Kind::SyncFound, -1, 0, {}});
                break;
            case phy::Demodulator::Event::HeaderReady:
                onHeader();
                break;
            case phy::Demodulator::Event::BodyReady:
                onBody();
                break;
            }
        }
    }

    void onHeader() {
        const std::vector<float> soft = demod.takeSoftBits();
        pendingHeader = assembler.onHeader(soft);
        if (!pendingHeader) {
            events.push_back(RxEvent{RxEvent::Kind::FrameBad, -1, 0, {}});
            demod.rejectHeader();
            return;
        }
        demod.acceptHeader(pendingHeader->mode, framing::bodyCodedBits(pendingHeader->payloadLen));
    }

    void onBody() {
        const std::vector<float> soft = demod.takeSoftBits();
        if (!pendingHeader) {
            return; // cannot happen with a well-behaved demodulator; ignore defensively
        }
        std::vector<RxEvent> out = assembler.onBody(*pendingHeader, soft);
        pendingHeader.reset();
        events.insert(events.end(), std::make_move_iterator(out.begin()), std::make_move_iterator(out.end()));
    }
};

Receiver::Receiver() : impl_(std::make_unique<Impl>()) {}
Receiver::~Receiver() = default;
Receiver::Receiver(Receiver&&) noexcept = default;
Receiver& Receiver::operator=(Receiver&&) noexcept = default;

void Receiver::push(std::span<const float> samples) {
    impl_->push(samples);
}

std::vector<RxEvent> Receiver::drain() {
    std::vector<RxEvent> out;
    out.swap(impl_->events);
    return out;
}

void Receiver::reset() {
    impl_->demod.reset();
    impl_->assembler.reset();
    impl_->pendingHeader.reset();
    impl_->events.clear();
}

} // namespace wt
