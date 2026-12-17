// wtx: development CLI. Parses argv into the command layer (cli/src) and returns its exit code.
#include "commands.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
// Ctrl-C: ask the running command to stop; it closes its audio device and returns normally.
extern "C" void onInterrupt(int /*signal*/) {
    wtx::stopRequested().store(true);
}
} // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, onInterrupt);
#ifdef SIGBREAK
    std::signal(SIGBREAK, onInterrupt); // Ctrl-Break on Windows
#endif
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); // message bytes go to stdout unmodified
#endif
    try {
        const std::vector<std::string> args(argv + 1, argv + argc);
        return wtx::run(args, std::cout, std::cerr);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return wtx::kExitUsage;
    }
}
