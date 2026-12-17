// Regression: every real recording in core/tests/fixtures still decodes to its expected text (T04).
#include "wav.hpp"

#include <doctest.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <wavtransfer/wavtransfer.hpp>

namespace fs = std::filesystem;

namespace {

std::string decodeFile(const fs::path& wav) {
    const auto samples = wtx::readWav(wav.string());
    wt::Receiver rx;
    rx.push(samples);
    for (const auto& e : rx.drain()) {
        if (e.kind == wt::RxEvent::Kind::MessageComplete) {
            return {e.message.begin(), e.message.end()};
        }
    }
    return "<no message>";
}

} // namespace

TEST_CASE("fixtures: every real recording decodes to its .txt") {
    const fs::path dir(WT_FIXTURE_DIR);
    int count = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".wav") {
            continue;
        }
        fs::path txt = entry.path();
        txt.replace_extension(".txt");
        INFO("fixture: " << entry.path().filename().string());
        REQUIRE(fs::exists(txt));
        std::ifstream in(txt, std::ios::binary);
        const std::string expected{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        CHECK(decodeFile(entry.path()) == expected);
        ++count;
    }
    if (count == 0) {
        MESSAGE("no recordings in core/tests/fixtures yet (see its README)");
    }
}
