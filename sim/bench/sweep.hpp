// wt-bench sweep: seeded trials of encode -> channel -> Receiver over a grid of impairments.
// Uses only the public API (wavtransfer.hpp) and wtsim.
#pragma once

#include <cstdint>
#include <vector>
#include <wavtransfer/wavtransfer.hpp>

namespace wt::bench {

struct SweepPoint {
    Mode mode = Mode::Fast;
    int repeats = 3;
    double snrDb = 10.0;
    bool bursts = false; // 20 ms every 400 ms
    double rt60Seconds = 0.0;
};

struct PointResult {
    int trials = 0;
    int successes = 0;              // exactly one MessageComplete, equal to the input
    std::int64_t framesSent = 0;    // total * repeats, summed over trials
    std::int64_t framesBad = 0;     // FrameBad with seq >= 0
    std::int64_t headersBad = 0;    // FrameBad with seq == -1
    std::int64_t falseMessages = 0; // MessageComplete events that differ from the input
};

std::vector<SweepPoint> fullSweep();
std::vector<SweepPoint> quickSweep();

// Runs `trials` seeded trials per point on `threads` worker threads. Results are in point order and
// independent of the thread count.
std::vector<PointResult> runSweep(const std::vector<SweepPoint>& points, int trials, unsigned threads);

} // namespace wt::bench
