#include "commands.hpp"

#include "audio.hpp"
#include "wav.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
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
constexpr std::size_t kSilenceCheckSamples = 3 * static_cast<std::size_t>(wt::kSampleRate);
constexpr float kSilentPeak = 0.003f; // about -50 dBFS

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
    if (name == "devices")
        return Command::Devices;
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

double parseSeconds(const std::string& v) {
    std::size_t used = 0;
    double s = 0.0;
    try {
        s = std::stod(v, &used);
    } catch (const std::exception&) {
        throw UsageError("--seconds needs a number, got '" + v + "'");
    }
    if (used != v.size() || !(s > 0.0) || s > 3600.0) {
        throw UsageError("--seconds must be in (0, 3600], got '" + v + "'");
    }
    return s;
}

void parseOption(Args& a, const std::string& opt, const std::string& value) {
    const bool transmits = a.command == Command::Encode || a.command == Command::Send;
    if (opt == "-t" && transmits) {
        a.text = value;
        a.haveText = true;
    } else if (opt == "-i" && a.command != Command::Listen && a.command != Command::Record) {
        a.inPath = value;
    } else if (opt == "-o" && (a.command == Command::Encode || a.command == Command::Record)) {
        a.outPath = value;
    } else if (opt == "--mode" && transmits) {
        a.tx.mode = parseMode(value);
    } else if (opt == "--repeats" && transmits) {
        a.tx.repeats = parseRepeats(value);
    } else if (opt == "--device" &&
               (a.command == Command::Send || a.command == Command::Listen || a.command == Command::Record)) {
        a.device = value;
    } else if (opt == "--seconds" && (a.command == Command::Listen || a.command == Command::Record)) {
        a.seconds = parseSeconds(value);
    } else {
        throw UsageError("unexpected option '" + opt + "'");
    }
}

void validate(const Args& a) {
    if (a.command == Command::Encode || a.command == Command::Send) {
        const char* name = a.command == Command::Encode ? "encode" : "send";
        if (a.haveText == !a.inPath.empty()) {
            throw UsageError(std::string(name) + " needs exactly one of -t \"text\" or -i msg.txt");
        }
        if (a.command == Command::Encode && a.outPath.empty()) {
            throw UsageError("encode needs -o out.wav");
        }
    } else if (a.command == Command::Decode && a.inPath.empty()) {
        throw UsageError("decode needs -i in.wav");
    } else if (a.command == Command::Record && (a.outPath.empty() || a.seconds <= 0.0)) {
        throw UsageError("record needs -o file.wav and --seconds N");
    }
}

std::vector<std::uint8_t> readBytes(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open '" + path + "'");
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> messageOf(const Args& a) {
    return a.haveText ? std::vector<std::uint8_t>(a.text.begin(), a.text.end()) : readBytes(a.inPath);
}

int runEncode(const Args& a, std::ostream& err) {
    const std::vector<std::uint8_t> msg = messageOf(a);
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

std::size_t secondsToSamples(double seconds) {
    return static_cast<std::size_t>(seconds * static_cast<double>(wt::kSampleRate));
}

int runSend(const Args& a, std::ostream& err) {
    const std::vector<std::uint8_t> msg = messageOf(a);
    const auto samples = wt::encode(msg, a.tx);
    const double seconds = static_cast<double>(samples.size()) / static_cast<double>(wt::kSampleRate);
    err << "sending " << msg.size() << " bytes (" << std::fixed << std::setprecision(1) << seconds
        << " s)...\n";
    err.flush();
    playBlocking(samples, stopRequested(), a.device);
    err << (stopRequested().load() ? "stopped\n" : "done\n");
    return kExitOk;
}

int runListen(const Args& a, std::ostream& out, std::ostream& err) {
    const std::size_t limit = a.seconds > 0.0 ? secondsToSamples(a.seconds) : 0;
    wt::Receiver rx;
    std::size_t heard = 0;
    err << "listening" << (limit ? "" : " until a message arrives") << " (Ctrl-C to stop)...\n";
    err.flush();
    Capture mic(a.device); // the microphone is open only inside this scope
    if (!mic.exclusive()) {
        err << "note: microphone opened in shared mode; Windows voice processing may mute the tones\n";
    }
    float peak = 0.0f;
    bool warned = false;
    while (!stopRequested().load() && (limit == 0 || heard < limit)) {
        const std::vector<float> chunk = mic.take();
        heard += chunk.size();
        for (const float v : chunk) {
            peak = std::max(peak, std::abs(v));
        }
        if (!warned && heard >= kSilenceCheckSamples && peak < kSilentPeak) {
            err << "warning: the microphone is (almost) silent - wrong or muted device? see 'wtx devices'\n";
            warned = true;
        }
        rx.push(chunk);
        for (const auto& e : rx.drain()) {
            if (report(e, out, err)) {
                return kExitOk;
            }
            err.flush();
        }
    }
    err << "no message\n";
    return kExitNoMessage;
}

int runRecord(const Args& a, std::ostream& err) {
    const std::size_t limit = secondsToSamples(a.seconds);
    std::vector<float> samples;
    samples.reserve(limit);
    err << "recording " << a.seconds << " s (Ctrl-C to stop early)...\n";
    err.flush();
    {
        Capture mic(a.device);
        if (!mic.exclusive()) {
            err << "note: microphone opened in shared mode; Windows voice processing may mute the tones\n";
        }
        while (!stopRequested().load() && samples.size() < limit) {
            const std::vector<float> chunk = mic.take();
            samples.insert(samples.end(), chunk.begin(), chunk.end());
        }
    }
    samples.resize(std::min(samples.size(), limit));
    writeWav(a.outPath, samples);
    err << "wrote " << a.outPath << "\n";
    return kExitOk;
}

int runDevices(std::ostream& out) {
    out << "outputs (* = default):\n";
    for (const auto& n : deviceNames(false)) {
        out << "  " << n << "\n";
    }
    out << "inputs (* = default):\n";
    for (const auto& n : deviceNames(true)) {
        out << "  " << n << "\n";
    }
    return kExitOk;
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
        return runSend(a, err);
    case Command::Listen:
        return runListen(a, out, err);
    case Command::Record:
        return runRecord(a, err);
    case Command::Devices:
        return runDevices(out);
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
    if (a.command == Command::Help || a.command == Command::Devices) {
        return a;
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
           "  wtx send -t \"text\" | -i msg.txt  [--mode fast|robust] [--repeats N] [--device NAME]\n"
           "  wtx listen [--seconds N] [--device NAME]   stops at the first message or after N s\n"
           "  wtx record -o file.wav --seconds N [--device NAME]\n"
           "  wtx devices                                lists speakers and microphones\n"
           "--device NAME picks the first device whose name contains NAME (e.g. \"speaker\", \"array\")\n"
           "exit codes: 0 = ok / message decoded, 1 = no message decoded, 2 = usage or I/O error\n";
}

std::atomic<bool>& stopRequested() {
    static std::atomic<bool> flag{false};
    return flag;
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
