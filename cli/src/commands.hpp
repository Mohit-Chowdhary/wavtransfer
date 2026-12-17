// wtx command layer: argument parsing and the encode/decode commands. All CLI I/O lives here.
#pragma once

#include <iosfwd>
#include <span>
#include <stdexcept>
#include <string>
#include <wavtransfer/wavtransfer.hpp>

namespace wtx {

enum class Command { Help, Encode, Decode, Send, Listen, Record };

struct Args {
    Command command = Command::Help;
    std::string text;    // encode -t
    std::string inPath;  // encode -i (message file) or decode -i (WAV)
    std::string outPath; // encode -o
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

} // namespace wtx
