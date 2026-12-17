# Implementation plan

Read `STATE.md` first. It holds ticket status, decisions and handoff notes. This file holds the ticket definitions, which only change through a STATE.md decision.

## Ticket rules
- Each ticket is a **vertical slice**: when it is done, something works end to end and is demonstrable.
- Each ticket is doable by a **fresh agent** that reads STATE.md, this ticket, and the listed specs.
- **Backend tickets** (C++ core, CLI, WASM engine) and **frontend tickets** (web UI) are never mixed.
- Frontend tickets **must** follow `docs/design/DESIGN.md` **and** the images in `docs/design/reference/`.
- A ticket may start only when all of its **Blockers** are `DONE` in STATE.md.
- "Done" means every acceptance criterion is met, `ctest` passes, CI is green, the code is clang-formatted, and STATE.md is updated.

## Overview

| ID | Title | Type | Blockers |
|---|---|---|---|
| T01 | Scaffold & project structure | backend / infra | none |
| T02 | Format v1 end to end over a simulated clean channel (C++ core + WAV CLI) | backend | T01 |
| T03 | Robustness: training, soft combining, impairment simulator, bench | backend | T02 |
| T04 | Live over-air CLI (speaker → mic) | backend | T03, H2 (for the final acceptance item only) |
| T05 | Web engine: WASM + crypto + audio I/O (no UI) | backend | T03 |
| T06 | Web UI + GitHub Pages deploy | frontend | T05, H1, H3 |

T04 and T05 can run in parallel once T03 is done.

Human tasks (an agent cannot do these): **H1** reference images, **H2** over-air test run, **H3** enable GitHub Pages, **H4** phone-to-phone test. They are tracked in STATE.md.

---

## T01: Scaffold & project structure
**Type:** backend / infra · **Blockers:** none
**Read first:** `docs/specs/architecture.md` (all), `docs/specs/phy.md` §1–3 (constants only)

**Goal:** a clean, enforced project skeleton so every later ticket only fills in modules.

**Scope**
- Move `main.cpp` and `AES/` to `legacy/`, with a short `legacy/README.md`: "original prototype; not built". Move `kissFFT/` to `third_party/kissfft/`. Vendor `doctest.h` (official release, v2.4.x) into `third_party/doctest/`.
- Delete the tracked binaries and WAVs (`main.exe`, `output.wav`) if they are tracked. Extend `.gitignore` with `build/`, `node_modules/`, `dist/`, `web/engine/src/wasm/`.
- Top-level `CMakeLists.txt` and `CMakePresets.json` (presets `dev`, `release`, `wasm`; `wasm` may be a stub that only configures). Targets:
  - `wtcore` (static lib)
  - `wtsim` (static lib)
  - `wtx` (exe; prints usage only)
  - `wt-bench` (exe; prints "not implemented")
  - `wt-tests` (doctest; registered with ctest)
- Warnings-as-errors on our targets only.
- `core/include/wavtransfer/wavtransfer.hpp` with the **complete public API** from architecture.md §3.1. `api.cpp` stubs throw `std::logic_error("not implemented: T02")`.
- One header per module (`codec.hpp`, `framing.hpp`, `phy.hpp`) with namespaces and brief doc comments. `phy/params.hpp` **fully filled** from phy.md tables.
- `.clang-format` (architecture.md §4) and `.github/workflows/ci.yml`: configure, build and ctest on `ubuntu-latest` and `windows-latest`.
- Rewrite `README.md`: what the project is, build commands, layout, "agents: read STATE.md".

**Acceptance criteria**
1. `cmake --preset dev`, `cmake --build --preset dev` and `ctest --preset dev` succeed locally on Windows and on CI (Ubuntu and Windows).
2. Tests exist and pass for:
   - every tone in `params.hpp` is a multiple of 125 Hz
   - channel bands don't overlap
   - FAST `W`·125 = Fs and ROBUST `W`·62.5 = Fs.
3. Including `wavtransfer.hpp` alone compiles in a test TU (self-contained header).
4. A deliberate warning (temporarily added) fails the build. Remove it again before finishing.
5. `legacy/` is not part of any target. The tree matches architecture.md §2, except for `web/`, which does not exist yet.
6. `clang-format --dry-run --Werror` passes on `core/ sim/ cli/`.

---

## T02: Format v1 end to end over a simulated clean channel
**Type:** backend · **Blockers:** T01
**Read first:** `docs/specs/architecture.md` §3–4, `docs/specs/phy.md` (all), `docs/specs/frame.md` (all)

**Goal:** text typed into the CLI goes out as a v1 WAV and comes back as the same bytes, including through a simulated channel with offset, gain and noise. This lands the whole on-air format (both modes, Hamming, interleaving, CRCs, multi-frame) in one slice.

**Scope**
- **codec**: CRC-16, CRC-32, Hamming(8,4) soft decoding, interleaver, `encodeBlock`/`decodeBlock`.
- **framing**: `packetize` (carousel order, random `msg_id`), header and body build/parse. Assembler v0: first CRC-valid copy wins, `MessageComplete` when all seqs are present. No soft combining yet.
- **phy**: the full transmit side (lead-in, chirp, gap, training, CPFSK header and body in either mode, gaps, fades). Receive side: streaming chirp sync, symbol timing, Goertzel ±δ soft values. Unity gains are fine; training is sent but may be ignored.
- **api.cpp**: `encode`, `estimateDurationSeconds`, `Receiver` wired together (demod ↔ framing handshake for the body length and mode).
- **sim**: `wt::sim::Channel` with `{seed, offsetSamples, gain, snrDb}` (AWGN). Must be deterministic per seed.
- **cli**: `wtx encode -i msg.txt|-t "text" -o out.wav [--mode fast|robust] [--repeats N]` and `wtx decode -i in.wav`. The decode command pushes the file in 1024-sample chunks and prints events and the message. WAV I/O lives in `cli/` (proper RIFF chunk parsing; mono 16-bit PCM at 48 kHz; reject anything else with a clear error).

**Acceptance criteria**
1. The frame.md §9 test vectors pass: CRC check values, Hamming exhaustive plus single-flip plus 2-erasure, interleaver identity.
2. End-to-end test, 100 seeded trials per mode: random message 1..300 bytes, offset 0..48000 samples, gain 0.05..1.0, SNR 20 dB, `repeats = 1`. The decoded message equals the input every time.
3. End-to-end test: a message pushed in random chunk sizes (1..5000 samples) decodes identically to one pushed in a single call.
4. `estimateDurationSeconds` equals `encode(...).size()/48000` within 1 ms for 1, 64, 65 and 1000 bytes, in both modes.
5. A manual CLI round trip works: `wtx encode -t "hello" -o h.wav && wtx decode -i h.wav` prints `hello`.
6. No includes violate the module dependency rules (architecture.md §3).

---

## T03: Robustness: training, soft combining, impairment simulator, bench
**Type:** backend · **Blockers:** T02
**Read first:** `docs/specs/phy.md` §6, `docs/specs/frame.md` §7–8, STATE.md handoff notes for T02

**Goal:** prove with numbers that the error correction and the resends actually survive realistic acoustic damage.

**Scope**
- **phy**: use training. Per-tone gains, per-tone noise floor, erasures, and channel disable (phy.md §6.3–6.4).
- **framing**: full Assembler. Soft combining across copies, clamping, completed-`msg_id` suppression for 60 s, eviction of in-flight messages beyond 4.
- **sim** gains these impairments, each switchable and seeded:
  - burst dropouts: zeroed spans, configurable length and rate
  - reverb: exponential-decay noise impulse response with a configurable RT60
  - speed mismatch: resampling ratio 1 ± ε, which covers Doppler and clock drift
  - band tilt: a simple low- and high-shelf (cheap speaker)
- **bench**: `wt-bench` sweeps SNR, burst rate and RT60 per mode and repeats, and prints a markdown table of frame error rate and message success rate.

**Acceptance criteria** (200 seeded trials each, message = 120 random bytes, FAST, `repeats = 3`, unless stated otherwise)
1. Success rate ≥ 95 % at SNR 6 dB + 20 ms bursts every 400 ms + RT60 150 ms + speed ratio 1.003.
2. ROBUST, same impairments but SNR 0 dB: ≥ 95 %.
3. Soft combining matters: there is a test configuration where `repeats = 3` succeeds ≥ 90 % while first-good-copy-only (a test hook) succeeds ≤ 60 %.
4. With one channel's band notched out (−40 dB), FAST still succeeds ≥ 95 % at SNR 15 dB. This proves erasures work.
5. No false messages: 60 s of pure noise and 60 s of music-like noise (a sum of random tones) produce zero `MessageComplete` events.
6. Bench output is committed to STATE.md under T03's handoff notes. If a target is missed, the measured values are recorded and the ticket is marked `BLOCKED` with an analysis, not silently relaxed.

---

## T04: Live over-air CLI
**Type:** backend · **Blockers:** T03; H2 for criterion 4 only
**Read first:** `docs/specs/architecture.md` §4 (rule 4: I/O only in cli), STATE.md handoff notes for T02 and T03

**Goal:** a real message crosses a real room.

**Scope**
- Vendor `miniaudio.h` into `third_party/miniaudio/`.
- `wtx send -t "text" [--mode] [--repeats]` plays the signal on the default output at 48 kHz.
- `wtx listen [--seconds N]` opens the default input at 48 kHz mono, streams it into `Receiver`, prints events live, and exits after the first message or N seconds. The mic is opened only for the duration of this command.
- `wtx record -o file.wav --seconds N` captures fixtures.
- Commit 2–3 short real recordings (≤ 10 s each, FAST, "hello world"-sized) to `core/tests/fixtures/`, plus a regression test that decodes each of them.

**Acceptance criteria**
1. `send` and `listen` work on Windows (the primary dev machine). Linux builds in CI (device tests are skipped in CI).
2. The fixture regression tests pass in ctest.
3. Ctrl-C during `listen` closes the device cleanly.
4. **H2 (human):** one device sends, another listens at about 1 m in a normal room at moderate volume. At least 9 of 10 FAST sends of a 50-byte message decode. Results are recorded in STATE.md.

---

## T05: Web engine: WASM + crypto + audio I/O
**Type:** backend (TypeScript and WASM, no product UI) · **Blockers:** T03
**Read first:** `docs/specs/web-engine.md` (all), `docs/specs/architecture.md` §3.1, STATE.md handoff notes for T02 and T03

**Goal:** a headless JS engine that the UI can call: `transmit(text, pass)` and `listen(pass, handlers)`.

**Scope**
- Implement web-engine.md:
  - CMake `wasm` preset and target `wtcore_wasm`
  - embind bindings
  - TS package with crypto, audio, the capture worklet and the public API
  - `npm run build:wasm`, `npm test`
- `harness.html`: a bare, unstyled manual test page (buttons: transmit, listen, stop; a log area). It is **not** the product UI.
- CI: add a job that installs emsdk, builds the WASM and runs Vitest.

**Acceptance criteria**
1. Vitest, in Node:
   - envelope round trip
   - a wrong passphrase gives `decrypt-failed`
   - a tampered byte gives `decrypt-failed`
   - text over the limit gives `message-too-long`.
2. Vitest: WASM `encode` → `decodeSamples` returns the original text for ASCII, emoji and a 2 KB string.
3. Vitest: the WASM `Receiver` fed in 128-sample chunks gives the same events as one big push.
4. The manual harness in Chrome on `localhost`, laptop speaker to its own mic, decodes a short message. Note the result in STATE.md.
5. After `ListenSession.stop()`, the browser shows no active mic indicator. This is checked manually and noted.
6. `index.ts` exports exactly the API in web-engine.md §4. TS strict, no `any` in the public types.

---

## T06: Web UI + GitHub Pages deploy
**Type:** frontend · **Blockers:** T05, H1 (reference images), H3 (Pages enabled)
**Read first:** `docs/design/DESIGN.md` (all), **every image in `docs/design/reference/`**, `docs/specs/web-engine.md` §4 (API only), STATE.md handoff notes for T05

**Goal:** the hosted product. Open the URL on two phones, type on one, press Record & Decrypt on the other, read the message.

**Scope**
- `web/app`: Vite and TypeScript, no UI framework unless a STATE.md decision says otherwise.
- Implements every panel, state and visual in DESIGN.md, matching the reference images. It imports only from `web/engine`. No DSP and no crypto in `web/app`.
- `.github/workflows/pages.yml`: build the WASM, the engine and the app, then deploy to GitHub Pages (HTTPS, so phones get mic access).

**Acceptance criteria**
1. Every state in DESIGN.md §6 can be reached and looks like the reference images. Add side-by-side screenshots (mobile 375 px and desktop 1280 px) to `docs/design/screenshots/`.
2. The mic is never opened before Record & Decrypt is pressed (checked through the browser permission indicator).
3. Lighthouse accessibility ≥ 95. Keyboard-only use works. Reduced motion is respected.
4. The deployed Pages URL works over HTTPS. The URL is recorded in STATE.md.
5. **H4 (human):** a phone-to-phone send of a 100-character message decodes. Result recorded in STATE.md.
