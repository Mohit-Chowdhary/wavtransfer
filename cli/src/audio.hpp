// Sound-card I/O for the CLI: default devices, 48 kHz mono float. The only file that knows miniaudio.
#pragma once

#include <atomic>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace wtx {

// Every device name below: `device` = "" means the system default, otherwise the first device whose
// name contains it (case-insensitive); no match throws std::runtime_error listing the devices.

// Names of the output (capture = false) or input (capture = true) devices; the default is marked " *".
std::vector<std::string> deviceNames(bool capture);

// Plays `samples` on the output device and returns when playback has finished (plus a short drain)
// or `stop` becomes true. Throws std::runtime_error if the device cannot be opened.
void playBlocking(std::span<const float> samples, const std::atomic<bool>& stop,
                  const std::string& device = "");

// Opens the input device on construction, in WASAPI exclusive mode where possible (it bypasses Windows'
// voice processing, which gates steady tones to silence: D-025), else shared. Opens it and closes it on
// destruction; nothing is captured outside an instance's lifetime. Throws std::runtime_error if the device
// cannot be opened.
class Capture {
public:
    explicit Capture(const std::string& device = "");
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    // Returns the samples captured since the last call, waiting up to ~100 ms for some to arrive.
    std::vector<float> take();

    // True if the device was opened in exclusive mode (no system effects).
    bool exclusive() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wtx
