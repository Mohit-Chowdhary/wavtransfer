// The public header must be self-contained: it is the first and only include here.
#include "wavtransfer/wavtransfer.hpp"

#include <doctest.h>

TEST_CASE("public header is self-contained and exposes the v1 constants") {
    CHECK(wt::kSampleRate == 48000);
    CHECK(wt::kMaxMessageBytes == 16320);
    wt::TxConfig cfg;
    CHECK(cfg.mode == wt::Mode::Fast);
    CHECK(cfg.repeats == 3);
}
