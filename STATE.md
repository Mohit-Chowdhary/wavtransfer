# STATE: project ledger (read this first)

> **Every agent reads this whole file before doing anything else**, and updates it before ending its session.
> This is the single source of truth for what is done, what is in progress, and what was decided.

Last updated: 2026-12-17 by orchestrator session (T01, T02 done; next: T03)

## 0. Agent protocol

1. **Read, in this order:**
   1. this file
   2. `docs/PLAN.md` (your ticket)
   3. the spec files your ticket lists under "Read first"
   4. the handoff notes below for that ticket's blockers
2. **Pick a ticket.** Take the lowest-numbered ticket whose status is `TODO` and whose blockers are all `DONE`. If the user named a ticket, take that one, but still check its blockers.
3. **Claim it before you write code.** Set the status to `IN PROGRESS` and fill in "Claimed" with the date and a short session note. One ticket per agent at a time.
4. **Follow the specs.** If you must deviate from a spec or the plan, update the spec file **and** add an entry to §3 Decisions in the same change. Never diverge silently.
5. **Stay in scope.** Do not do other tickets' work. If you find a bug or need outside your ticket, add it to §5 Open issues.
6. **Finish properly:**
   - Check every acceptance criterion and tick it in the ticket's handoff section.
   - Set the status to `DONE`.
   - Write handoff notes: what you built, where it lives, deviations, measured numbers, gotchas for the next agent.
   - Update §2 if the repo layout changed.
7. **If blocked:** set `BLOCKED`, explain why in the handoff notes, and list what would unblock it.
8. Commit only when the user asks. Never commit `.env` or secrets.

Statuses: `TODO` · `IN PROGRESS` · `BLOCKED` · `DONE`

## 1. Ticket board

| ID | Title | Type | Blockers | Status | Claimed |
|---|---|---|---|---|---|
| T01 | Scaffold & project structure | backend/infra | none | DONE | 2026-12-17, orchestrator session |
| T02 | Format v1 end to end, simulated clean channel | backend | T01 | DONE | 2026-12-17, orchestrator + 3 subagents (codec+framing, phy, sim+cli) |
| T03 | Robustness: training, soft combining, sim, bench | backend | T02 | TODO | |
| T04 | Live over-air CLI | backend | T03, H2 (crit. 4) | TODO | |
| T05 | Web engine: WASM + crypto + audio I/O | backend | T03 | TODO | |
| T06 | Web UI + GitHub Pages deploy | frontend | T05, H1, H3 | TODO | |

### Human tasks (agents cannot do these: ask the user)

| ID | Task | Needed by | Status |
|---|---|---|---|
| H1 | Put UI reference images (mobile + desktop, key states) in `docs/design/reference/` | T06 | TODO |
| H2 | Run the over-air test (2 devices, ~1 m, 10 sends) and report results | T04 crit. 4 | TODO |
| H3 | Enable GitHub Pages (Settings → Pages → Source: GitHub Actions) | T06 | TODO |
| H4 | Phone-to-phone test of the deployed site | T06 crit. 5 | TODO |

## 2. Current repo layout

Matches `docs/specs/architecture.md` §2 (`web/` does not exist yet). Quick map:
```
CMakeLists.txt, CMakePresets.json (dev / release / wasm-stub), .clang-format, .github/workflows/ci.yml
core/include/wavtransfer/wavtransfer.hpp   public API (complete; api.cpp stubs throw "not implemented: T02")
core/src/{codec,framing,phy}/<m>.hpp       module interfaces (fixed in T01; see D-012)
core/src/phy/params.hpp                    all PHY constants, filled from phy.md
core/src/<m>/*.cpp                         globbed into lib wt_<m>
core/tests/{base,codec,framing,phy,e2e}/   one doctest exe per folder (wt-tests-<name>)
sim/{include/wtsim/channel.hpp, src/, tests/, bench/}
cli/main.cpp (+ cli/src/*.cpp → wtx_lib, cli/tests/ once src exists)
third_party/{kissfft,doctest}   legacy/ (not built)   docs/
```
Build: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`.
Single area: `cmake --build --preset dev --target wt-tests-codec && ctest --preset dev -R codec`.

## 3. Decisions log

Append only. Never edit old entries; supersede them with a new one.

| # | Date | Decision | Why |
|---|---|---|---|
| D-001 | 2026-12-17 | Target is **over the air** (speaker → mic), not only file to file | User goal |
| D-002 | 2026-12-17 | Architecture is a **C++ core → WASM in a static web page** on GitHub Pages. No FastAPI or server | The mic is on the client; a static HTTPS host gives phones mic access; no audio leaves the device |
| D-003 | 2026-12-17 | Crypto is a **library: AES-256-GCM via WebCrypto**, key from PBKDF2-SHA256 (600k). The hand-written AES moves to `legacy/` as a learning artifact | ECB was insecure; GCM authenticates; it is built into browsers |
| D-004 | 2026-12-17 | The core is crypto-agnostic (opaque bytes). The CLI sends raw bytes (no crypto) | Keeps the core small; the CLI is a dev/test tool |
| D-005 | 2026-12-17 | 6-channel CPFSK with a separate band per channel (500 Hz tone spacing, 750 Hz guard bands), 1.5–8.25 kHz | Avoids inter-channel leakage; Doppler (≤ ~75 Hz) is far below the spacing; phone-speaker friendly |
| D-006 | 2026-12-17 | 10 ms FAST symbols with a 2 ms guard; a 20 ms ROBUST mode is optional. Header and training are always ROBUST | Reverb, not Doppler, is the main threat; the guard handles it without halving the speed |
| D-007 | 2026-12-17 | Hamming(8,4) with **soft ML decoding** + per-block interleaving + CRC-16 header / CRC-32 body | Hamming was required by the user; soft decoding handles erasures for free |
| D-008 | 2026-12-17 | Resending = a **carousel of repeats with soft combining** (chase combining) per `(msg_id, seq)` | The link is one-way, so ARQ is impossible; combining beats picking one copy |
| D-009 | 2026-12-17 | **The receiver listens only after the user presses Record & Decrypt.** No always-on listening | User requirement; privacy |
| D-010 | 2026-12-17 | No WAV export in v1. WAV *decode* (upload) is kept as a debug feature | Export adds little; decoding fixtures helps debugging |
| D-011 | 2026-12-17 | Sample rate 48 kHz everywhere | The browser AudioContext default; avoids resampling in the hot path |
| D-012 | 2026-12-17 | Internal module interfaces are **fixed in the T01 headers** (`codec.hpp`, `framing.hpp`, `phy.hpp`, incl. the `Demodulator` poll/accept/reject handshake). One static lib + one test exe per module | Lets T02 modules be built in parallel by separate agents; the linker enforces the dependency rules |
| D-014 | 2026-12-17 | phy.md §5 ROBUST reference size corrected to 206 400 samples (≈ 4.30 s); the formula was right, the number was wrong | Found by the T02 phy agent |
| D-015 | 2026-12-17 | After `rejectHeader()` the sync search resumes at chirp start + 4800 (not the header end). Correlator floors ‖x‖² at 1e-8/sample so digital silence gives ρ ≈ 0 (local constant in correlator.cpp) | A false sync must not hide a real chirp starting just after it; avoid divide-by-zero |
| D-016 | 2026-12-17 | Same `msg_id` with a different `total` = a new message (the old in-flight state is dropped). `MessageComplete` has `seq = -1` and comes after its frame's `FrameOk`. Completed msgIds still get their header accepted (body read, then silently ignored) | Unspecified edge cases in frame.md §8, resolved by the T02 framing agent |
| D-013 | 2026-12-17 | Warnings include `-Wshadow -Wconversion` (with `-Werror`). MinGW links statically (`-static`) | Stricter numeric hygiene in DSP code; avoids 0xc0000139 from mismatched runtime DLLs on PATH |

## 4. Handoff notes (one section per ticket, written by the agent that finishes it)

### T01 — DONE 2026-12-17
Acceptance: [x] 1 build+ctest pass locally (MinGW g++ 16, Ninja, CMake 4.0); CI workflow written but **not yet run** (nothing pushed) · [x] 2 params tests · [x] 3 self-contained public header test · [x] 4 deliberate unused-variable warning failed the build, then removed · [x] 5 legacy not built, tree matches spec · [x] 6 clang-format clean.
Notes for next agents:
- clang-format is not on PATH here. It was installed with `pip install --user clang-format`; the exe is at `%APPDATA%\Python\Python313\Scripts\clang-format.exe`.
- `-Wconversion` is on: cast explicitly (`static_cast<float>`), and use `std::size_t` for indices.
- Module stubs `core/src/<m>/<m>.cpp` are empty placeholders. Replace or extend them.
- Parallel agents: build in your **own** build dir (`cmake -S . -B build/<name> -G Ninja`) and only your own targets.

### T02 — DONE 2026-12-17
Acceptance: [x] 1 frame.md §9 vectors (codec 12 cases, framing 14 cases) · [x] 2 e2e 100 seeded trials per mode (1..300 B, offset 0..48000, gain 0.05..1, SNR 20 dB, repeats 1): **100/100 both modes** · [x] 3 random chunk sizes give identical events · [x] 4 `estimateDurationSeconds` == encode length (1/64/65/1000 B, both modes, repeats 1 and 3) · [x] 5 `wtx encode -t "hello" -o h.wav && wtx decode -i h.wav` prints `hello` (also ROBUST, 3 repeats) · [x] 6 module deps enforced by per-module libs; grep found no cross-includes.
Test suite: 7 areas (base, codec, framing, phy, e2e, sim, cli), all pass. e2e takes ~50 s in Debug (`WT_E2E_TRIALS=5` env var for quick runs).
Where things are:
- codec: `codec.cpp` (CRCs, interleaver), private `hamming.{hpp,cpp}`.
- framing: `framing.cpp` (header, packetize), private `body.{hpp,cpp}`, `assembler.cpp`. **T03 hook:** add the soft accumulator to `FrameSlot` and combine in `Impl::decodeSlot`/`onBody`.
- phy: `modulator.cpp`, `demodulator.cpp` (states Search/Train/Header/AwaitDecision/Body; 4096-sample slices; absolute sample positions), `correlator.{hpp,cpp}` (kissfft overlap-save, block 16384), `symbol.{hpp,cpp}` (`appendSoftValues` already implements the full §6.4 gain/erasure formula), `dsp.{hpp,cpp}`, `history.hpp`. **T03 hook:** `calibrationFromTraining()` in symbol.cpp returns unity; fill it in (the T0/T1/T2 energies are already measured and passed in).
- api: `core/src/api.cpp` drives the Demodulator poll loop and feeds the Assembler; it calls `advance()` on every 4096-sample slice.
- sim: `sim/src/channel.cpp` (AWGN, offset, gain). cli: `cli/src/{wav,commands}.{hpp,cpp}`, `cli/main.cpp`.
Measured: sync ρ = 0.994 on a modulated frame; max ρ on 10 s of white noise = 0.065 (threshold 0.35). Sync is reported ~0.34 s late (block buffering), which doesn't affect timing accuracy.
Gotchas:
- The Demodulator stops processing after HeaderReady until `acceptHeader`/`rejectHeader`. Respond inside the same poll loop, and keep polling afterwards.
- `wtx` WAV reader accepts only PCM16 mono 48 kHz (WAVE_FORMAT_EXTENSIBLE is rejected) and scales by 1/32767. `wtx decode` prints 1-based "frame k/N"; a bad header prints "header bad".
- CI has still never run (nothing pushed).

### T03
_Not started._ (Bench results table goes here.)

### T04
_Not started._ (H2 over-air results go here.)

### T05
_Not started._

### T06
_Not started._ (Deployed URL and H4 results go here.)

## 5. Open issues / questions

| # | Raised | Issue | Owner |
|---|---|---|---|
| Q-001 | 2026-12-17 | Is speed acceptable? FAST is 37.5 B/s after Hamming. With 3 repeats and frame overhead, a 100-character message (145 B with the envelope) takes ≈ 18 s (≈ 6 s with repeats = 1). Options after the T03 bench: lower default repeats, 8 channels, or a cheaper header | user |
| Q-002 | 2026-12-17 | Does iOS Safari honour `sampleRate: 48000` and disable echo cancellation? Check during T05/T06 | T05 agent |
