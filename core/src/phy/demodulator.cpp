// Receive side: streaming SEARCH -> TRAIN -> HEADER -> (await decision) -> BODY -> SEARCH (phy.md 6).
#include "phy/correlator.hpp"
#include "phy/history.hpp"
#include "phy/phy.hpp"
#include "phy/symbol.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <stdexcept>
#include <utility>

namespace wt::phy {
namespace {

using detail::SamplePos;

constexpr std::size_t kFeedChunk = 4096; // input is processed in slices to keep history bounded
constexpr std::size_t kHeaderSymbols = detail::symbolsFor(kHeaderCodedBits);
constexpr SamplePos kTrainingOffset = kChirpSamples + kPostChirpGap; // chirp start -> training start

// Threshold crossing, then the maximum over the next kSyncRefineSamples (phy.md 6.1).
class PeakPicker {
public:
    // Feed rho for chirp start t (increasing t). Returns true once the peak is decided.
    bool feed(SamplePos t, float rho) {
        if (candidate_ < 0 && rho < kSyncThreshold) {
            return false;
        }
        if (candidate_ < 0) {
            candidate_ = t;
        }
        if (rho > bestRho_) {
            bestRho_ = rho;
            best_ = t;
        }
        return t >= candidate_ + kSyncRefineSamples;
    }
    SamplePos best() const { return best_; }
    void reset() { *this = PeakPicker{}; }

private:
    SamplePos candidate_ = -1;
    SamplePos best_ = -1;
    float bestRho_ = -1.0f;
};

// Decision sharpness of one symbol: mean over channels of |e1 - e0| / (e1 + e0). A window that
// straddles a symbol boundary mixes two tones on every channel whose bit changed, lowering it.
double contrast(const detail::ToneEnergies& e) {
    double sum = 0.0;
    for (std::size_t k = 0; k < detail::kNumChannels; ++k) {
        sum += std::abs(e.e1[k] - e.e0[k]) / (e.e1[k] + e.e0[k] + 1e-30);
    }
    return sum / static_cast<double>(detail::kNumChannels);
}

// Second-order early-late timing loop (D-017). Positions are fractional absolute samples.
class TimingLoop {
public:
    void start(double firstSymbol) {
        next_ = firstSymbol;
        ratio_ = 0.0;
    }
    double next() const { return next_; }
    // early/late: contrast of windows shifted by -probe/+probe. Advances to the next symbol.
    void advance(int symbolLen, double early, double late, int probe) {
        const double d = (early - late) / (early + late + 1e-12); // > 0: we are late
        const double err = -d * probe;                            // samples to move (negative = earlier)
        ratio_ = std::clamp(ratio_ + kTrackBeta * err / symbolLen, -kTrackMaxRatio, kTrackMaxRatio);
        next_ += symbolLen * (1.0 + ratio_) + kTrackAlpha * err;
    }
    void advanceUntracked(int symbolLen) { next_ += symbolLen * (1.0 + ratio_); }

private:
    double next_ = 0.0;
    double ratio_ = 0.0; // estimated (receiver - sender) clock/speed mismatch
};

} // namespace

struct Demodulator::Impl {
    enum class State { Search, Train, Header, AwaitDecision, Body };

    detail::SyncCorrelator correlator;
    std::vector<float> rho;
    std::vector<double> hannFast = detail::hannWindow(kFastTiming.window);
    std::vector<double> hannRobust = detail::hannWindow(kRobustTiming.window);
    detail::SampleHistory history;
    State state = State::Search;
    PeakPicker picker;
    SamplePos searchPos = 0; // SEARCH: start of the next correlation block
    SamplePos syncPos = 0;   // chirp start of the current frame
    SamplePos nextSym = 0;   // start of the next symbol (guard included), = floor(loop.next())
    TimingLoop loop;
    std::size_t symIndex = 0;
    Mode bodyMode = Mode::Fast;
    std::size_t bodyBits = 0;
    std::array<detail::ToneEnergies, kTrainingSymbols> training{};
    detail::ToneCalibration calibration = detail::unityCalibration();
    std::vector<float> soft;
    std::deque<std::pair<Event, std::vector<float>>> events;
    std::vector<float> taken;

    void feed(std::span<const float> x);
    void run();
    bool stepSearch();
    bool stepSymbol();
    bool tracking() const;
    void onSymbol(const detail::ToneEnergies& e);
    void finishHeader();
    void finishBody();
    void restartSearch(SamplePos from);
    const ModeTiming& symbolTiming() const;
    SamplePos earliestNeeded() const;
};

void Demodulator::Impl::feed(std::span<const float> x) {
    while (!x.empty()) {
        if (state == State::AwaitDecision) {
            history.append(x); // resumed by acceptHeader / rejectHeader
            return;
        }
        const std::size_t n = std::min(kFeedChunk, x.size());
        history.append(x.first(n));
        x = x.subspan(n);
        run();
    }
}

void Demodulator::Impl::run() {
    bool progressed = true;
    while (progressed && state != State::AwaitDecision) {
        progressed = state == State::Search ? stepSearch() : stepSymbol();
    }
    history.discardBefore(earliestNeeded());
}

bool Demodulator::Impl::stepSearch() {
    if (!history.has(searchPos, detail::SyncCorrelator::kBlock)) {
        return false;
    }
    correlator.compute(history.view(searchPos, detail::SyncCorrelator::kBlock), rho);
    for (std::size_t j = 0; j < rho.size(); ++j) {
        if (picker.feed(searchPos + static_cast<SamplePos>(j), rho[j])) {
            syncPos = picker.best();
            loop.start(static_cast<double>(syncPos + kTrainingOffset));
            nextSym = syncPos + kTrainingOffset;
            symIndex = 0;
            state = State::Train;
            events.emplace_back(Event::Sync, std::vector<float>{});
            return true;
        }
    }
    searchPos += static_cast<SamplePos>(rho.size());
    return true;
}

bool Demodulator::Impl::stepSymbol() {
    const ModeTiming& t = symbolTiming();
    const int probe = t.guard / 2;
    const auto& hann = (&t == &kFastTiming) ? hannFast : hannRobust;
    // Window centred in the symbol: [start + G/2, start + G/2 + W); probes at +-G/2 around it.
    const SamplePos start = static_cast<SamplePos>(std::floor(loop.next()));
    const SamplePos windowStart = start + probe;
    if (!history.has(windowStart - probe, hann.size() + 2 * static_cast<std::size_t>(probe))) {
        return false;
    }
    const detail::ToneEnergies e = detail::measureSymbol(history.view(windowStart, hann.size()), hann);
    if (tracking()) {
        const auto early = detail::measureSymbol(history.view(windowStart - probe, hann.size()), hann);
        const auto late = detail::measureSymbol(history.view(windowStart + probe, hann.size()), hann);
        loop.advance(t.symbol, contrast(early), contrast(late), probe);
    } else {
        loop.advanceUntracked(t.symbol);
    }
    nextSym = static_cast<SamplePos>(std::floor(loop.next()));
    onSymbol(e);
    return true;
}

// Track on every symbol with signal on all channels: training T0/T1, header, body (not silent T2).
bool Demodulator::Impl::tracking() const {
    return !(state == State::Train && symIndex == kTrainingSymbols - 1);
}

void Demodulator::Impl::onSymbol(const detail::ToneEnergies& e) {
    if (state == State::Train) {
        training[symIndex++] = e;
        if (symIndex == training.size()) {
            calibration = detail::calibrationFromTraining(training);
            symIndex = 0;
            state = State::Header;
        }
        return;
    }
    detail::appendSoftValues(e, calibration, soft);
    if (state == State::Header && ++symIndex == kHeaderSymbols) {
        finishHeader();
    } else if (state == State::Body && soft.size() >= bodyBits) {
        finishBody();
    }
}

void Demodulator::Impl::finishHeader() {
    soft.resize(kHeaderCodedBits);
    detail::removeChannelBias(soft);
    events.emplace_back(Event::HeaderReady, std::exchange(soft, {}));
    state = State::AwaitDecision;
}

void Demodulator::Impl::finishBody() {
    soft.resize(bodyBits);
    detail::removeChannelBias(soft);
    events.emplace_back(Event::BodyReady, std::exchange(soft, {}));
    restartSearch(nextSym);
}

void Demodulator::Impl::restartSearch(SamplePos from) {
    soft.clear();
    picker.reset();
    searchPos = std::max(from, history.begin());
    state = State::Search;
}

const ModeTiming& Demodulator::Impl::symbolTiming() const {
    return state == State::Body ? timing(bodyMode) : kRobustTiming;
}

SamplePos Demodulator::Impl::earliestNeeded() const {
    switch (state) {
    case State::Search:
        return searchPos;
    case State::Body:
        return nextSym;
    default:
        return syncPos + kChirpSamples; // rejectHeader() resumes the search here
    }
}

Demodulator::Demodulator() : impl_(std::make_unique<Impl>()) {}
Demodulator::~Demodulator() = default;
Demodulator::Demodulator(Demodulator&&) noexcept = default;
Demodulator& Demodulator::operator=(Demodulator&&) noexcept = default;

void Demodulator::push(std::span<const float> samples) {
    impl_->feed(samples);
}

Demodulator::Event Demodulator::poll() {
    if (impl_->events.empty()) {
        return Event::None;
    }
    auto [event, bits] = std::move(impl_->events.front());
    impl_->events.pop_front();
    impl_->taken = std::move(bits);
    return event;
}

std::vector<float> Demodulator::takeSoftBits() {
    return std::exchange(impl_->taken, {});
}

void Demodulator::acceptHeader(Mode bodyMode, std::size_t bodyBits) {
    if (impl_->state != Impl::State::AwaitDecision) {
        throw std::logic_error("Demodulator::acceptHeader: no header is pending");
    }
    impl_->bodyMode = bodyMode;
    impl_->bodyBits = bodyBits;
    impl_->state = Impl::State::Body;
    if (bodyBits == 0) {
        impl_->finishBody();
    }
    impl_->run();
}

void Demodulator::rejectHeader() {
    if (impl_->state != Impl::State::AwaitDecision) {
        throw std::logic_error("Demodulator::rejectHeader: no header is pending");
    }
    impl_->restartSearch(impl_->syncPos + kChirpSamples);
    impl_->run();
}

void Demodulator::reset() {
    impl_ = std::make_unique<Impl>();
}

} // namespace wt::phy
