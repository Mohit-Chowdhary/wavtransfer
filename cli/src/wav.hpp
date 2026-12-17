// WAV file I/O for the CLI: 48 kHz mono 16-bit PCM only.
#pragma once

#include <span>
#include <string>
#include <vector>

namespace wtx {

// Reads a RIFF/WAVE file. Walks chunks (unknown chunks such as LIST are skipped, odd sizes are padded).
// Accepts only PCM (format 1), 1 channel, 16 bits, 48000 Hz; anything else throws std::runtime_error
// naming what was found. Samples are scaled to [-1, 1].
std::vector<float> readWav(const std::string& path);

// Writes 48 kHz mono 16-bit PCM. Samples are clamped to [-1, 1] and rounded to nearest.
// Throws std::runtime_error if the file cannot be written.
void writeWav(const std::string& path, std::span<const float> samples);

} // namespace wtx
