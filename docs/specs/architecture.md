# Architecture spec

Status: **v1 (frozen unless a STATE.md decision changes it)**. Owner of changes: whoever logs a decision in `STATE.md`.

## 1. What the system is

WavTransfer sends short encrypted text messages **over the air** using sound. A sender plays an acoustic multi-channel FSK signal through a speaker. A receiver listens through a microphone, **only while the user has pressed "Record & Decrypt"**, and decodes and decrypts the message.

```
SEND:     text ─► AES-256-GCM envelope (web) ─► bytes ─► wt::encode() ─► float samples ─► speaker
RECEIVE:  mic ─► float samples ─► wt::Receiver.push() ─► bytes ─► envelope decrypt (web) ─► text
```

The **C++ core treats messages as opaque bytes**: it knows nothing about text or crypto. Encryption lives in the web engine (WebCrypto). The CLI sends raw bytes and exists for development and over-air testing.

## 2. Repository layout (target after T01)

```
CLAUDE.md                 → tells agents to read STATE.md first
STATE.md                  → ledger: ticket status, decisions, handoffs (READ FIRST)
README.md
CMakeLists.txt            → top-level; options WT_BUILD_TESTS, WT_BUILD_CLI, WT_BUILD_SIM
CMakePresets.json         → presets: dev (native debug), release, wasm
.clang-format
.github/workflows/        → ci.yml (native build + tests); pages.yml added in T06
docs/
  PLAN.md                 → tickets
  specs/architecture.md   → this file
  specs/phy.md            → acoustic signal: tones, timing, sync, detection, modes
  specs/frame.md          → frame format, FEC, CRC, interleaving, carousel, reassembly
  specs/web-engine.md     → WASM bindings, JS engine API, crypto envelope, audio I/O
  design/DESIGN.md        → UI spec
  design/reference/       → reference images for the UI (provided by a human, task H1)
core/                     → the modem library (static lib `wtcore`), C++20, no I/O
  include/wavtransfer/wavtransfer.hpp   → THE ONLY public header
  src/api.cpp             → implements the public API by wiring the modules
  src/codec/              → CRC, Hamming(8,4), interleaver   (module: codec)
  src/framing/            → packetizer + assembler            (module: framing)
  src/phy/                → modulator + demodulator + sync    (module: phy)
  tests/<area>/           → one doctest exe per area: base, codec, framing, phy, e2e (+ sim, cli)
sim/                      → channel simulator lib `wtsim` (include/, src/, tests/) + `wt-bench` (bench/)
cli/                      → `wtx`: main.cpp + src/ (lib `wtx_lib`: WAV I/O, commands) + tests/
web/
  engine/                 → TS package: WASM glue + crypto + audio I/O (no UI)
  app/                    → Vite + TypeScript UI (no DSP, no crypto)
third_party/              → kissfft, doctest, miniaudio (vendored, never modified)
legacy/                   → original main.cpp + hand-written AES (kept as a learning artifact, not built by default)
```

## 3. Modules and interfaces (few, deep, small surface)

Dependency direction (an arrow means "may include"); **no other includes are allowed**:

```
api.cpp ─► framing ─► codec
api.cpp ─► phy
sim     ─► (std only)
cli     ─► wavtransfer.hpp (public API only) + sim (optional, for --simulate)
web/engine (C++ bindings) ─► wavtransfer.hpp only
```

`phy` never sees bytes or CRCs, only bits and soft values. `codec` never sees samples.

### 3.1 Public API (`core/include/wavtransfer/wavtransfer.hpp`)

This is the whole public surface. Changing it requires a decision entry in STATE.md.

```cpp
namespace wt {

inline constexpr int kSampleRate = 48000;
inline constexpr std::size_t kMaxMessageBytes = 255 * 64;   // see frame.md

enum class Mode : std::uint8_t { Fast = 0, Robust = 1 };

struct TxConfig {
    Mode mode = Mode::Fast;
    int repeats = 3;          // carousel passes, 1..8
};

// Bytes -> mono float samples at kSampleRate in [-1, 1]. Throws std::invalid_argument on bad input.
std::vector<float> encode(std::span<const std::uint8_t> message, const TxConfig& cfg = {});

// Estimated on-air duration in seconds for a message of n bytes (for UI).
double estimateDurationSeconds(std::size_t n, const TxConfig& cfg = {});

struct RxEvent {
    enum class Kind : std::uint8_t { SyncFound, FrameOk, FrameBad, MessageComplete };
    Kind kind;
    int seq = -1;                        // FrameOk/FrameBad: frame index, else -1
    int total = 0;                       // frames in the message, 0 if unknown
    std::vector<std::uint8_t> message;   // only for MessageComplete
};

// Streaming receiver. Feed any-sized chunks; collect events.
class Receiver {
public:
    Receiver();
    ~Receiver();
    Receiver(Receiver&&) noexcept;
    Receiver& operator=(Receiver&&) noexcept;
    void push(std::span<const float> samples);
    std::vector<RxEvent> drain();   // returns and clears pending events
    void reset();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wt
```

Each module is its own static library (`wt_codec`, `wt_framing`, `wt_phy`; `wtcore` = api.cpp plus those), so the linker enforces the dependency rules. Module sources are globbed: add `.cpp` files freely inside your module folder.

### 3.2 Internal module headers

Each module exposes **exactly one header** `core/src/<module>/<module>.hpp`. Other files in the module are private.

- **codec** (`wt::codec`), pure functions:
  - `std::vector<float> encodeBlock(std::span<const uint8_t> bytes)` → coded, interleaved bits as ±1.0 floats (bit 1 → +1, bit 0 → −1).
  - `std::optional<std::vector<uint8_t>> decodeBlock(std::span<const float> soft, std::size_t nBytes)` → de-interleaves, soft-decodes Hamming, returns bytes (no CRC check; framing does that).
  - `uint32_t crc32(span)`, `uint16_t crc16(span)`.
- **framing** (`wt::framing`):
  - `struct FrameHeader { ... }` (frame.md §2).
  - `std::vector<FrameTx> packetize(span<const uint8_t> msg, const TxConfig&)`: the frames to send, in carousel order, each with coded header bits and coded body bits.
  - `class Assembler { std::vector<RxEvent> onHeader(...); std::vector<RxEvent> onBody(...); }`: soft-combines copies and emits events.
- **phy** (`wt::phy`):
  - `std::vector<float> modulate(const std::vector<FrameTx>&, Mode)` → samples (preamble, training, symbols, gaps, fades).
  - `class Demodulator { void push(span<const float>); std::optional<SoftFrame> pollHeader(); ... }`: streaming sync plus per-symbol soft values. The exact shape is up to the T02 implementer, but it must stay one header with a small surface.
  - `params.hpp` is the one constants table (tones, timings), shared within phy only.

## 4. Engineering rules (enforced in review)

1. C++20; warnings are errors (`-Wall -Wextra -Wpedantic -Werror` / `/W4 /WX`) for our code, not third_party.
2. Formatting by `.clang-format` (based on LLVM, 4-space indent, 110 columns). Run it before finishing a ticket.
3. No raw `new`/`delete`, no globals except `constexpr`, no `using namespace` in headers.
4. The core does no I/O (no files, no audio devices, no printing). Only `cli/` and `web/` do I/O.
5. Every module has unit tests; every ticket adds at least one **end-to-end** test (encode → sim channel → Receiver → bytes equal).
6. Magic numbers live in `phy/params.hpp` or the frame constants header, and match the spec tables.
7. Keep functions small (aim for 60 lines or fewer). Prefer a free function over a class when there is no state.
8. Third-party code is vendored under `third_party/` and never edited.
9. Specs are the source of truth. If implementation must diverge, update the spec **and** log a decision in STATE.md in the same change.

## 5. Toolchain

- CMake ≥ 3.24, Ninja recommended. Native: MSVC 2022, MinGW g++ ≥ 12, or clang ≥ 15.
- Tests: doctest (vendored single header), run by `ctest`.
- WASM: Emscripten (emsdk latest), embind, `-sMODULARIZE -sEXPORT_ES6`.
- Web: Node ≥ 20, Vite, TypeScript strict, Vitest.
