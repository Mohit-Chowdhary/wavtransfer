// wt-bench: sweeps channel impairments and prints frame error and message success rates.
// Usage: wt-bench [--trials N (default 20)] [--quick]
#include "sweep.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

struct Options {
    int trials = 20;
    bool quick = false;
    bool ok = true;
};

Options parse(int argc, char** argv) {
    Options o;
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--quick") {
            o.quick = true;
        } else if (args[i] == "--trials" && i + 1 < args.size()) {
            o.trials = std::stoi(std::string(args[++i]));
            o.ok = o.ok && o.trials > 0;
        } else {
            o.ok = false;
        }
    }
    return o;
}

std::string fmt(const char* f, double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

double ratio(std::int64_t a, std::int64_t b) {
    return b > 0 ? static_cast<double>(a) / static_cast<double>(b) : 0.0;
}

void printRow(const wt::bench::SweepPoint& p, const wt::bench::PointResult& r) {
    std::cout << "| " << (p.mode == wt::Mode::Fast ? "fast" : "robust") << " | " << p.repeats << " | "
              << fmt("%.0f", p.snrDb) << " | " << (p.bursts ? "20ms/400ms" : "off") << " | "
              << fmt("%.2f", p.rt60Seconds) << " | " << fmt("%.3f", ratio(r.framesBad, r.framesSent)) << " | "
              << fmt("%.2f", ratio(r.headersBad, r.trials)) << " | "
              << fmt("%.1f", 100.0 * ratio(r.successes, r.trials)) << " % | " << r.falseMessages << " |\n";
}

void printTable(const std::vector<wt::bench::SweepPoint>& points,
                const std::vector<wt::bench::PointResult>& results, int trials) {
    std::cout
        << "Fixed: 120-byte random message, offset 0..24000, gain 0.5, speed 1.003, low shelf -6 dB @400 Hz, "
           "high shelf -3 dB @6 kHz. "
        << trials << " trials per row.\n\n"
        << "| mode | repeats | SNR dB | bursts | RT60 s | frame err rate | hdr fails/trial | success | "
           "false msgs |\n"
        << "|---|---|---|---|---|---|---|---|---|\n";
    for (std::size_t i = 0; i < points.size(); ++i) {
        printRow(points[i], results[i]);
    }
}

} // namespace

int main(int argc, char** argv) {
    const Options opt = parse(argc, argv);
    if (!opt.ok) {
        std::cerr << "usage: wt-bench [--trials N] [--quick]\n";
        return 2;
    }
    const auto points = opt.quick ? wt::bench::quickSweep() : wt::bench::fullSweep();
    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    const auto start = std::chrono::steady_clock::now();
    const auto results = wt::bench::runSweep(points, opt.trials, threads);
    const std::chrono::duration<double> wall = std::chrono::steady_clock::now() - start;
    printTable(points, results, opt.trials);
    std::cout << "\nWall time: " << fmt("%.1f", wall.count()) << " s on " << threads << " threads\n";
    return 0;
}
