# wavtransfer

Send short encrypted text messages **over the air with sound**. One device plays a multi-channel
FSK signal through its speaker; another listens with its mic (only while you press
**Record & Decrypt**), decodes it, and decrypts it.

```
text → AES-256-GCM (browser) → bytes → C++ modem (6-channel CPFSK, Hamming(8,4), CRC, repeats) → speaker
mic → C++ streaming receiver (chirp sync, soft decoding, combining) → bytes → decrypt → text
```

> **Agents / contributors: read [`STATE.md`](STATE.md) first.** Tickets live in
> [`docs/PLAN.md`](docs/PLAN.md), specs in [`docs/specs/`](docs/specs/).

## Build (native)

Needs CMake ≥ 3.24, Ninja, and a C++20 compiler (MSVC 2022, MinGW g++ ≥ 12, or clang ≥ 15).

```
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

## Layout

| Path | What |
|---|---|
| `core/` | Modem library `wtcore` (no I/O). Public API: `core/include/wavtransfer/wavtransfer.hpp` |
| `sim/` | Channel simulator `wtsim` + `wt-bench` (test-only) |
| `cli/` | `wtx` dev CLI (WAV encode/decode, live send/listen) |
| `web/` | Browser engine (WASM) and UI. Coming in T05/T06 |
| `third_party/` | Vendored kissfft, doctest (never edited) |
| `legacy/` | Original prototype, not built |
| `docs/` | Plan, specs, design |
