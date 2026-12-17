#include "framing/framing.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest.h>
#include <random>
#include <vector>

using namespace wt;
using namespace wt::framing;
using Kind = RxEvent::Kind;

namespace {

constexpr std::size_t kSixtySeconds = 60 * 48000;

std::vector<std::uint8_t> randomBytes(std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dist(0, 255);
    std::vector<std::uint8_t> out(n);
    for (auto& b : out) {
        b = static_cast<std::uint8_t>(dist(rng));
    }
    return out;
}

std::vector<RxEvent> feed(Assembler& a, const FrameTx& f) {
    const auto h = a.onHeader(f.headerBits);
    REQUIRE(h.has_value());
    return a.onBody(*h, f.bodyBits);
}

std::vector<RxEvent> feedAll(Assembler& a, const std::vector<FrameTx>& frames) {
    std::vector<RxEvent> all;
    for (const auto& f : frames) {
        auto ev = feed(a, f);
        all.insert(all.end(), ev.begin(), ev.end());
    }
    return all;
}

std::size_t count(const std::vector<RxEvent>& ev, Kind k) {
    return static_cast<std::size_t>(
        std::count_if(ev.begin(), ev.end(), [k](const RxEvent& e) { return e.kind == k; }));
}

const RxEvent* findComplete(const std::vector<RxEvent>& ev) {
    auto it =
        std::find_if(ev.begin(), ev.end(), [](const RxEvent& e) { return e.kind == Kind::MessageComplete; });
    return it == ev.end() ? nullptr : &*it;
}

FrameTx corrupted(FrameTx f) {
    for (std::size_t i = 0; i < 16; ++i) { // flip 16 bits: two whole codewords' worth -> CRC fails
        f.bodyBits[i * 8] = -f.bodyBits[i * 8];
        f.bodyBits[i * 8 + 1] = -f.bodyBits[i * 8 + 1];
    }
    return f;
}

} // namespace

TEST_CASE("assembler: packetize -> feed -> MessageComplete equals input") {
    for (const std::size_t n : {std::size_t{1}, std::size_t{64}, std::size_t{65}, std::size_t{300}}) {
        CAPTURE(n);
        const auto msg = randomBytes(n, static_cast<unsigned>(n));
        Assembler a;
        const auto ev = feedAll(a, packetize(msg, TxConfig{Mode::Fast, 1}, 5));
        const std::size_t total = (n + 63) / 64;
        CHECK(count(ev, Kind::FrameOk) == total);
        CHECK(count(ev, Kind::FrameBad) == 0);
        const RxEvent* done = findComplete(ev);
        REQUIRE(done != nullptr);
        CHECK(done->message == msg);
        CHECK(done->total == static_cast<int>(total));
        CHECK(done->seq == -1);
        CHECK(ev.back().kind == Kind::MessageComplete);
    }
}

TEST_CASE("assembler: out-of-order and duplicate frames") {
    const auto msg = randomBytes(200, 3); // 4 frames
    const auto frames = packetize(msg, TxConfig{Mode::Robust, 1}, 9);
    Assembler a;
    CHECK(count(feed(a, frames[2]), Kind::FrameOk) == 1);
    CHECK(feed(a, frames[2]).empty()); // duplicate of a good frame: no event
    const auto ev0 = feed(a, frames[0]);
    REQUIRE(ev0.size() == 1);
    CHECK(ev0[0].seq == 0);
    CHECK(ev0[0].total == 4);
    CHECK(count(feed(a, frames[3]), Kind::FrameOk) == 1);
    const auto last = feed(a, frames[1]);
    const RxEvent* done = findComplete(last);
    REQUIRE(done != nullptr);
    CHECK(done->message == msg);
}

TEST_CASE("assembler: corrupted copy gives FrameBad, a later good copy gives FrameOk") {
    const auto msg = randomBytes(100, 4); // 2 frames
    const auto frames = packetize(msg, TxConfig{Mode::Fast, 1}, 11);
    Assembler a;
    const auto bad = feed(a, corrupted(frames[1]));
    REQUIRE(bad.size() == 1);
    CHECK(bad[0].kind == Kind::FrameBad);
    CHECK(bad[0].seq == 1);
    CHECK(bad[0].total == 2);
    const auto ok = feed(a, frames[1]);
    REQUIRE(ok.size() == 1);
    CHECK(ok[0].kind == Kind::FrameOk);
    CHECK(findComplete(feed(a, frames[0])) != nullptr);
}

TEST_CASE("assembler: body under the wrong header fails CRC") {
    const auto frames = packetize(randomBytes(128, 5), TxConfig{Mode::Fast, 1}, 1);
    Assembler a;
    const auto h0 = a.onHeader(frames[0].headerBits);
    REQUIRE(h0.has_value());
    const auto ev = a.onBody(*h0, frames[1].bodyBits); // same length, wrong seq
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].kind == Kind::FrameBad);
}

TEST_CASE("assembler: corrupted header -> nullopt") {
    auto f = packetize(randomBytes(10, 6), TxConfig{}, 1)[0];
    for (std::size_t i = 0; i < 32; ++i) {
        f.headerBits[i] = -f.headerBits[i];
    }
    Assembler a;
    CHECK_FALSE(a.onHeader(f.headerBits).has_value());
    CHECK_FALSE(a.onHeader(std::vector<float>(127, 1.0f)).has_value());
}

TEST_CASE("assembler: completed msgId suppressed for 60 s of audio") {
    const auto msg = randomBytes(10, 7);
    const auto frames = packetize(msg, TxConfig{Mode::Fast, 1}, 42);
    Assembler a;
    REQUIRE(findComplete(feed(a, frames[0])) != nullptr);
    CHECK(feed(a, frames[0]).empty());
    a.advance(kSixtySeconds - 1);
    CHECK(feed(a, frames[0]).empty());
    a.advance(1);
    CHECK(findComplete(feed(a, frames[0])) != nullptr);
}

TEST_CASE("assembler: reset forgets completed messages") {
    const auto frames = packetize(randomBytes(10, 8), TxConfig{Mode::Fast, 1}, 42);
    Assembler a;
    REQUIRE(findComplete(feed(a, frames[0])) != nullptr);
    a.reset();
    CHECK(findComplete(feed(a, frames[0])) != nullptr);
}

TEST_CASE("assembler: reset drops partial messages") {
    const auto msg = randomBytes(100, 9);
    const auto frames = packetize(msg, TxConfig{Mode::Fast, 1}, 3);
    Assembler a;
    feed(a, frames[0]);
    a.reset();
    CHECK(findComplete(feed(a, frames[1])) == nullptr);
    CHECK(findComplete(feed(a, frames[0])) != nullptr);
}

TEST_CASE("assembler: at most 4 messages in flight, oldest evicted") {
    std::vector<std::vector<FrameTx>> msgs;
    for (std::uint8_t id = 0; id < 5; ++id) {
        msgs.push_back(packetize(randomBytes(100, id + 20U), TxConfig{Mode::Fast, 1}, id));
    }
    Assembler a;
    for (const auto& m : msgs) { // first frame of 5 messages: message 0 gets evicted
        CHECK(count(feed(a, m[0]), Kind::FrameOk) == 1);
    }
    CHECK(findComplete(feed(a, msgs[0][1])) == nullptr); // restarted from scratch
    // message 0 now evicted message 1; messages 2..4 are still intact
    for (std::size_t i = 2; i < 5; ++i) {
        CHECK(findComplete(feed(a, msgs[i][1])) != nullptr);
    }
    CHECK(findComplete(feed(a, msgs[1][1])) == nullptr);
}

TEST_CASE("assembler: move keeps state") {
    const auto frames = packetize(randomBytes(100, 30), TxConfig{Mode::Fast, 1}, 2);
    Assembler a;
    feed(a, frames[0]);
    Assembler b = std::move(a);
    CHECK(findComplete(feed(b, frames[1])) != nullptr);
}
