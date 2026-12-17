#include "commands.hpp"

#include "wav.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ostream>
#include <vector>

namespace wtx {
namespace {

constexpr std::size_t kChunk = 1024;
constexpr int kMinRepeats = 1;
constexpr int kMaxRepeats = 8;

Command parseCommand(const std::string& name) {
    if (name == "encode")
        return Command::Encode;
    if (name == "decode")
        return Command::Decode;
    if (name == "send")
        return Command::Send;
    if (name == "listen")
        return Command::Listen;
    if (name == "record")
        return Command::Record;
    if (name == "help" || name == "--help" || name == "-h")
        return Command::Help;
    throw UsageError("unknown command '" + name + "'");
}

wt::Mode parseMode(const std::string& v) {
    if (v == "fast")
        return wt::Mode::Fast;
    if (v == "robust")
        return wt::Mode::Robust;
    throw UsageError("--mode must be 'fast' or 'robust', got '" + v + "'");
}

int parseRepeats(const std::string& v) {
    std::size_t used = 0;
    int n = 0;
    try {
        n = std::stoi(v, &used);
    } catch (const std::exception&) {
        throw UsageError("--repeats needs a number, got '" + v + "'");
    }
    if (used != v.size() || n < kMinRepeats || n > kMaxRepeats) {
        throw UsageError("--repeats must be an integer in 1..8, got '" + v + "'");
    }
    return n;
}

void parseOption(Args& a, const std::string& opt, const std::string& value) {
    if (opt == "-t" && a.command == Command::Encode) {
        a.text = value;
        a.haveText = true;
    } else if (opt == "-i") {
        a.inPath = value;
    } else if (opt == "-o" && a.command == Command::Encode) {
        a.outPath = value;
    } else if (opt == "--mode" && a.command == Command::Encode) {
        a.tx.mode = parseMode(value);
    } else if (opt == "--repeats" && a.command == Command::Encode) {
        a.tx.repeats = parseRepeats(value);
    } else {
        throw UsageError("unexpected option '" + opt + "'");
    }
}

void validate(const Args& a) {
    if (a.command == Command::Encode) {
        if (a.haveText == !a.inPath.empty()) {
            throw UsageError("encode needs exactly one of -t \"text\" or -i msg.txt");
        }
        if (a.outPath.empty()) {
            throw UsageError("encode needs -o out.wav");
        }
    } else if (a.command == Command::Decode && a.inPath.empty()) {
        throw UsageError("decode needs -i in.wav");
    }
}

std::vector<std::uint8_t> readBytes(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open '" + path + "'");
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int runEncode(const Args& a, std::ostream& err) {
    const std::vector<std::uint8_t> msg =
        a.haveText ? std::vector<std::uint8_t>(a.text.begin(), a.text.end()) : readBytes(a.inPath);
    const auto samples = wt::encode(msg, a.tx);
    writeWav(a.outPath, samples);
    const double seconds = static_cast<double>(samples.size()) / static_cast<double>(wt::kSampleRate);
    err << "wrote " << a.outPath << ": " << msg.size() << " bytes, " << std::fixed << std::setprecision(2)
        << seconds << " s\n";
    return kExitOk;
}

// Prints one event; returns true if it completed a message.
bool report(const wt::RxEvent& e, std::ostream& out, std::ostream& err) {
    switch (e.kind) {
    case wt::RxEvent::Kind::SyncFound:
        err << "sync\n";
        return false;
    case wt::RxEvent::Kind::FrameOk:
        err << "frame " << e.seq + 1 << "/" << e.total << " ok\n";
        return false;
    case wt::RxEvent::Kind::FrameBad:
        if (e.seq < 0) {
            err << "header bad\n";
        } else {
            err << "frame " << e.seq + 1 << "/" << e.total << " bad\n";
        }
        return false;
    case wt::RxEvent::Kind::MessageComplete:
        out.write(reinterpret_cast<const char*>(e.message.data()),
                  static_cast<std::streamsize>(e.message.size()));
        out << '\n';
        out.flush();
        return true;
    }
    return false;
}

int runDecode(const Args& a, std::ostream& out, std::ostream& err) {
    const auto samples = readWav(a.inPath);
    const std::span<const float> all(samples);
    wt::Receiver rx;
    int messages = 0;
    for (std::size_t pos = 0; pos < all.size(); pos += kChunk) {
        rx.push(all.subspan(pos, std::min(kChunk, all.size() - pos)));
        for (const auto& e : rx.drain()) {
            messages += report(e, out, err) ? 1 : 0;
        }
    }
    return messages > 0 ? kExitOk : kExitNoMessage;
}

int dispatch(const Args& a, std::ostream& out, std::ostream& err) {
    switch (a.command) {
    case Command::Help:
        printUsage(out);
        return kExitOk;
    case Command::Encode:
        return runEncode(a, err);
    case Command::Decode:
        return runDecode(a, out, err);
    case Command::Send:
    case Command::Listen:
    case Command::Record:
        err << "error: not implemented yet (T04)\n";
        printUsage(err);
        return kExitUsage;
    }
    return kExitUsage;
}

} // namespace

Args parseArgs(std::span<const std::string> argv) {
    Args a;
    if (argv.empty()) {
        return a;
    }
    a.command = parseCommand(argv[0]);
    if (a.command == Command::Help || a.command == Command::Send || a.command == Command::Listen ||
        a.command == Command::Record) {
        return a; // T04 commands are not parsed yet
    }
    for (std::size_t i = 1; i < argv.size(); i += 2) {
        if (i + 1 >= argv.size()) {
            throw UsageError("option '" + argv[i] + "' needs a value");
        }
        parseOption(a, argv[i], argv[i + 1]);
    }
    validate(a);
    return a;
}

void printUsage(std::ostream& out) {
    out << "wtx - wavtransfer CLI\n"
           "usage:\n"
           "  wtx encode -t \"text\" | -i msg.txt  -o out.wav [--mode fast|robust] [--repeats N]\n"
           "  wtx decode -i in.wav\n"
           "  wtx send -t \"text\" [--mode fast|robust] [--repeats N]  (T04)\n"
           "  wtx listen [--seconds N]                               (T04)\n"
           "  wtx record -o file.wav --seconds N                     (T04)\n"
           "exit codes: 0 = ok / message decoded, 1 = no message decoded, 2 = usage or I/O error\n";
}

int run(std::span<const std::string> argv, std::ostream& out, std::ostream& err) {
    Args a;
    try {
        a = parseArgs(argv);
    } catch (const UsageError& e) {
        err << "error: " << e.what() << "\n";
        printUsage(err);
        return kExitUsage;
    }
    try {
        return dispatch(a, out, err);
    } catch (const std::exception& e) {
        err << "error: " << e.what() << "\n";
        return kExitUsage;
    }
}

} // namespace wtx
