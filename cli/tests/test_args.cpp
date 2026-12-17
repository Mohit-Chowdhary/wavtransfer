#include "commands.hpp"

#include <doctest.h>
#include <sstream>
#include <string>
#include <vector>

namespace {

wtx::Args parse(std::vector<std::string> v) {
    return wtx::parseArgs(v);
}

int runArgs(std::vector<std::string> v, std::string& outText, std::string& errText) {
    std::ostringstream out;
    std::ostringstream err;
    const int code = wtx::run(v, out, err);
    outText = out.str();
    errText = err.str();
    return code;
}

} // namespace

TEST_CASE("args: no arguments and --help mean help") {
    CHECK(parse({}).command == wtx::Command::Help);
    CHECK(parse({"--help"}).command == wtx::Command::Help);
    std::string out;
    std::string err;
    CHECK(runArgs({}, out, err) == wtx::kExitOk);
    CHECK(out.find("usage") != std::string::npos);
}

TEST_CASE("args: valid encode combinations") {
    const auto a = parse({"encode", "-t", "hello", "-o", "h.wav"});
    CHECK(a.command == wtx::Command::Encode);
    CHECK(a.haveText);
    CHECK(a.text == "hello");
    CHECK(a.outPath == "h.wav");
    CHECK(a.tx.mode == wt::Mode::Fast);
    CHECK(a.tx.repeats == 3);

    const auto b = parse({"encode", "-i", "msg.txt", "-o", "o.wav", "--mode", "robust", "--repeats", "8"});
    CHECK_FALSE(b.haveText);
    CHECK(b.inPath == "msg.txt");
    CHECK(b.tx.mode == wt::Mode::Robust);
    CHECK(b.tx.repeats == 8);

    CHECK(parse({"encode", "--repeats", "1", "-o", "o.wav", "-t", "x"}).tx.repeats == 1);
}

TEST_CASE("args: valid decode") {
    const auto a = parse({"decode", "-i", "in.wav"});
    CHECK(a.command == wtx::Command::Decode);
    CHECK(a.inPath == "in.wav");
}

TEST_CASE("args: invalid combinations throw UsageError") {
    CHECK_THROWS_AS(parse({"encode", "-t", "hi"}), wtx::UsageError);                      // missing -o
    CHECK_THROWS_AS(parse({"encode", "-o", "o.wav"}), wtx::UsageError);                   // no input
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-i", "f", "-o", "o"}), wtx::UsageError); // both inputs
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-o", "o", "--mode", "turbo"}), wtx::UsageError);
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-o", "o", "--repeats", "0"}), wtx::UsageError);
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-o", "o", "--repeats", "9"}), wtx::UsageError);
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-o", "o", "--repeats", "3x"}), wtx::UsageError);
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-o", "o", "--repeats", "abc"}), wtx::UsageError);
    CHECK_THROWS_AS(parse({"encode", "-t", "a", "-o"}), wtx::UsageError);          // missing value
    CHECK_THROWS_AS(parse({"decode"}), wtx::UsageError);                           // missing -i
    CHECK_THROWS_AS(parse({"decode", "-i", "x.wav", "-o", "y"}), wtx::UsageError); // -o not allowed
    CHECK_THROWS_AS(parse({"frobnicate"}), wtx::UsageError);
}

TEST_CASE("run: usage errors exit 2 (device commands are only parsed here, never run)") {
    std::string out;
    std::string err;
    CHECK(runArgs({"encode", "-t", "hi"}, out, err) == wtx::kExitUsage);
    CHECK(err.find("usage") != std::string::npos);
    CHECK(runArgs({"send"}, out, err) == wtx::kExitUsage);                     // no message
    CHECK(runArgs({"record", "-o", "x.wav"}, out, err) == wtx::kExitUsage);    // no --seconds
    CHECK(runArgs({"listen", "--seconds", "0"}, out, err) == wtx::kExitUsage); // out of range
    CHECK(runArgs({"listen", "-o", "x.wav"}, out, err) == wtx::kExitUsage);    // option not allowed
}

TEST_CASE("args: send / listen / record") {
    const auto send = parse({"send", "-t", "hey", "--mode", "robust", "--repeats", "2"});
    CHECK(send.command == wtx::Command::Send);
    CHECK(send.text == "hey");
    CHECK(send.tx.mode == wt::Mode::Robust);
    CHECK(send.tx.repeats == 2);
    CHECK_THROWS_AS(parse({"send", "-t", "a", "-o", "x.wav"}), wtx::UsageError);
    CHECK(parse({"listen"}).seconds == 0.0);
    CHECK(parse({"listen", "--seconds", "12.5"}).seconds == 12.5);
    CHECK_THROWS_AS(parse({"listen", "--seconds", "abc"}), wtx::UsageError);
    const auto rec = parse({"record", "-o", "f.wav", "--seconds", "8"});
    CHECK(rec.command == wtx::Command::Record);
    CHECK(rec.outPath == "f.wav");
    CHECK(rec.seconds == 8.0);
    CHECK(parse({"listen", "--device", "array"}).device == "array");
    CHECK(parse({"devices"}).command == wtx::Command::Devices);
    CHECK_THROWS_AS(parse({"decode", "-i", "x.wav", "--device", "a"}), wtx::UsageError);
}

TEST_CASE("run: decode of a missing file is an I/O error (exit 2)") {
    std::string out;
    std::string err;
    CHECK(runArgs({"decode", "-i", "this-file-does-not-exist.wav"}, out, err) == wtx::kExitUsage);
    CHECK(err.find("cannot open") != std::string::npos);
}
