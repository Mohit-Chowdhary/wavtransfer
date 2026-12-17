// wtx command layer: argument parsing and the encode/decode commands. All CLI I/O lives here.
#pragma once

#include <atomic>
#include <iosfwd>
#include <span>
#include <stdexcept>
#include <string>
#include <wavtransfer/wavtransfer.hpp>

namespace wtx {

enum class Command { Help, Encode, Decode, Send, Listen, Record, Devices };

struct Args {
    Command command = Command::Help;
    std::string text;     // encode/send -t
    std::string inPath;   // encode/send -i (message file) or decode -i (WAV)
    std::string outPath;  // encode/record -o
    std::string device;   // send/listen/record --device (name part; empty = system default)
    double seconds = 0.0; // listen (0 = until the first message) / record (required)
    bool haveText = false;
    wt::TxConfig tx;
};

// Bad command line. run() prints the message plus usage and returns kExitUsage.
class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline constexpr int kExitOk = 0;
inline constexpr int kExitNoMessage = 1;
inline constexpr int kExitUsage = 2;

// argv without the program name. Throws UsageError.
Args parseArgs(std::span<const std::string> argv);

void printUsage(std::ostream& out);

// Parses and runs a command. Message bytes go to `out`, events/diagnostics to `err`.
// Returns 0 = message decoded / command succeeded, 1 = no message decoded, 2 = usage or I/O error.
int run(std::span<const std::string> argv, std::ostream& out, std::ostream& err);

// Set by the Ctrl-C handler in main(); send/listen/record stop and close their device when it is set.
std::atomic<bool>& stopRequested();

} // namespace wtx
