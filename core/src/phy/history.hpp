// Sliding window of input samples addressed by absolute sample position.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wt::phy::detail {

using SamplePos = std::int64_t;

class SampleHistory {
public:
    void append(std::span<const float> x) { buf_.insert(buf_.end(), x.begin(), x.end()); }

    SamplePos begin() const { return start_; }
    SamplePos end() const { return start_ + static_cast<SamplePos>(buf_.size()); }
    bool has(SamplePos from, std::size_t count) const {
        return from >= start_ && from + static_cast<SamplePos>(count) <= end();
    }
    // Precondition: has(from, count).
    std::span<const float> view(SamplePos from, std::size_t count) const {
        return std::span<const float>(buf_).subspan(static_cast<std::size_t>(from - start_), count);
    }
    // Drops samples before `pos`, in batches so the erase cost stays amortized.
    void discardBefore(SamplePos pos) {
        if (pos - start_ < kTrimBatch) {
            return;
        }
        const auto drop = static_cast<std::size_t>(std::min(pos, end()) - start_);
        buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(drop));
        start_ += static_cast<SamplePos>(drop);
    }

private:
    static constexpr SamplePos kTrimBatch = 24000;
    std::vector<float> buf_;
    SamplePos start_ = 0;
};

} // namespace wt::phy::detail
