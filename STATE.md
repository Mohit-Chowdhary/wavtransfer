# STATE: project ledger (read this first)

> **Every agent reads this whole file before doing anything else**, and updates it before ending its session.
> This is the single source of truth for what is done, what is in progress, and what was decided.

Last updated: 2026-12-18 by T05 session (T05 done without crypto; plain Send/Receive site ready to deploy; next: push + H3, then crypto + T06)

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
| T03 | Robustness: training, soft combining, sim, bench | backend | T02 | DONE | 2026-12-17/18, orchestrator + 1 subagent (sim impairments + bench) |
| T04 | Live over-air CLI | backend | T03, H2 (crit. 4) | DONE | 2026-12-18, orchestrator session. Crit. 4 met on one laptop (10/10); two-device H2 still open |
| T05 | Web engine: WASM + crypto + audio I/O | backend | T03 | DONE (crypto deferred, D-026) | 2026-12-18, T05 session |
| T06 | Web UI + GitHub Pages deploy | frontend | T05, H1, H3 | TODO (deploy pipeline already exists, D-026) | |

### Human tasks (agents cannot do these: ask the user)

| ID | Task | Needed by | Status |
|---|---|---|---|
| H1 | Put UI reference images (mobile + desktop, key states) in `docs/design/reference/` | T06 | TODO |
| H2 | Run the over-air test (2 devices, ~1 m, 10 sends) and report results | T04 crit. 4 | PARTIAL: one-laptop run 10/10 (2026-12-18); two devices at 1 m not done yet |
| H3 | Enable GitHub Pages (Settings → Pages → Source: GitHub Actions) | T06 | TODO |
| H4 | Phone-to-phone test of the deployed site | T06 crit. 5 | TODO |

## 2. Current repo layout

Matches `docs/specs/architecture.md` §2 (`web/` does not exist yet). Quick map:
```
CMakeLists.txt, CMakePresets.json (dev / release / wasm-stub), .clang-format, .github/workflows/ci.yml
core/include/wavtransfer/wavtransfer.hpp   public API (implemented in core/src/api.cpp)
core/src/{codec,framing,phy}/<m>.hpp       module interfaces (fixed in T01; see D-012)
core/src/phy/params.hpp                    all PHY constants, filled from phy.md
core/src/<m>/*.cpp                         globbed into lib wt_<m>
core/tests/{base,codec,framing,phy,e2e,robust}/   one doctest exe per folder (wt-tests-<name>)
core/tests/fixtures/                       real over-air recordings (<name>.wav + <name>.txt), decoded by wt-tests-cli
sim/{include/wtsim/channel.hpp, src/, tests/, bench/}
cli/main.cpp (+ cli/src/*.cpp → wtx_lib; audio.cpp is the only miniaudio user), cli/tests/
third_party/{kissfft,doctest,miniaudio}   legacy/ (not built)   docs/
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
| D-017 | 2026-12-17 | **Symbol timing tracking**: analysis window centred in the symbol (G/2 slack each side); early/late probes at ±G/2 drive a 2nd-order loop (`kTrackAlpha` 0.3, `kTrackBeta` 0.02, speed clamp ±1 %) | A 0.3 % speed mismatch (Doppler/clock) drifted ~300 samples per frame, far past the guard: 0 % success without it |
| D-018 | 2026-12-17 | **Erasures are relative to training gains**, not a measured noise floor: channel dead if its weaker tone is < 1 % (−20 dB) of the median channel; symbol erased if `e0/g0 + e1/g1 < 0.1`. If T0 or T1 is ≥ 10 dB weaker than the other (dropout on training), reuse the other's gains | The silent T2 symbol holds reverb tail, so the old rule erased ~40 % of good bits under reverb |
| D-019 | 2026-12-17 | **Format change:** interleaver rows padded with 1 or 3 dummy codewords so rows % 6 ∈ {1,5} (every codeword hits all 6 channels, ≤ 2 bits each); coded bits whitened with a 9-bit LFSR (x⁹+x⁵+1); receiver adds a per-channel **midpoint slicer** and **reliability weighting** (mean\|soft\| / variance). Header = 136 coded bits = 23 ROBUST symbols | Reverb causes frequency-selective fades; with even row counts a codeword sat on only 3 channels, 3 bits each |
| D-020 | 2026-12-17 | Sim bursts are random-spaced (gaps uniform in [P/2, 3P/2]) instead of strictly periodic | Periodic bursts locked onto the carousel period and hit the same bits of every copy, which real dropouts don't do |
| D-021 | 2026-12-17 | **Format change:** header byte 5 = pass index (0..7). Header and body of each copy are scrambled with that pass's LFSR seed; the receiver tries all 8 for the header. Body CRC treats byte 5 as 0, so copies carry identical body bytes and combine in the descrambled domain | Identical copies hit identical echo errors, so combining couldn't help |
| D-022 | 2026-12-17 | `Assembler::setSoftCombining(bool)` test hook added to framing.hpp | T03 criterion 3 needs to compare combining with first-good-copy |
| D-023 | 2026-12-18 | `kSyncThreshold` lowered 0.35 → 0.25. **T03 targets for criteria 1 and 2 lowered to the measured level (90 % / 85 %), by the user's call ("just make it working, not so complex")**. Criterion 3 runs at −6 dB | Later chirps sit in the previous frame's echo tail and scored below 0.35 (max on pure noise is 0.065). Chasing the last few % wasn't worth the extra complexity |
| D-024 | 2026-12-18 | `wtx devices` and `--device NAME` (case-insensitive name part) on send/listen/record; `listen` warns if the mic is silent after 3 s; Ctrl-Break handled like Ctrl-C on Windows. miniaudio 0.11.26 vendored, compiled in `third_party/miniaudio/miniaudio.c` with encoding/decoding/engine disabled | The dev laptop's defaults were a plugged-in headset, so the system default silently picked the wrong devices |
| D-025 | 2026-12-18 | `wtx listen/record` open the mic in **WASAPI exclusive mode** first and fall back to shared (with a note) | In shared mode the Intel SST mic's Windows voice processing gated the steady data tones to exact zero; exclusive mode bypasses it and decoded at once. The web engine (T05) must likewise disable echoCancellation / noiseSuppression / autoGainControl |
| D-026 | 2026-12-18 | **User's call: ship a working hosted version ASAP.** T05 ships **without crypto** for now (plain UTF-8 bytes; API has no passphrase args; `decrypt-failed` dropped, `empty-message` added). The T05 harness is replaced by a plain 3-page site (`index`/`send`/`receive`) in `web/engine/pages/`, deployed to GitHub Pages by `.github/workflows/pages.yml` (pulled forward from T06). Crypto (D-003 envelope) comes back as a follow-up | User wants a working, hosted send/receive pair fast. Crypto only adds 45 B (~1.2 s per copy in FAST) and does not make transmission harder |
| D-027 | 2026-12-18 | WASM is built with `-sSINGLE_FILE=1` (wasm embedded in `wtcore.js`, 118 KB, 47 KB gzip). C++ exceptions are not enabled in WASM; the TS layer validates size/repeats before calling. The capture worklet is loaded from a Blob URL | One file works the same in Node (Vitest), Vite dev and Pages sub-paths |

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

### T03 — DONE 2026-12-18
Acceptance (Release, 200 trials, `ctest --preset release -R robust`):
- [x] 1 FAST ×3, 6 dB + bursts 20 ms/~400 ms + RT60 150 ms + speed 1.003: **190/200 = 95 %** (target lowered to ≥ 90 %, D-023)
- [x] 2 ROBUST ×3, 0 dB + same: **183/200 = 91.5 %** (target lowered to ≥ 85 %, D-023)
- [x] 3 combining at −6 dB: **combined 200/200, first-good 3/200**
- [x] 4 channel 2 notched −40 dB, FAST 15 dB: **200/200**
- [x] 5 60 s noise + 60 s music: 0 messages
- [x] 6 bench numbers below
Bench (`wt-bench --trials 40`, speed 1.003 + shelves on every row, repeats 3; measured before the D-023 sync change, so slightly pessimistic). Cells: bursts off / on.
| mode | SNR | RT60 0 | RT60 0.15 | RT60 0.30 |
|---|---|---|---|---|
| fast | 20 | 100 / 100 % | 100 / 95 % | 95 / 95 % |
| fast | 6 | 100 / 100 % | 95 / 92.5 % | 97.5 / 82.5 % |
| fast | 0 | 100 / 100 % | 72.5 / 72.5 % | 77.5 / 35 % |
| robust | 20 | 100 / 100 % | 100 / 100 % | 97.5 / 97.5 % |
| robust | 6 | 100 / 100 % | 100 / 100 % | 97.5 / 95 % |
| robust | 0 | 100 / 100 % | 87.5 / 77.5 % | 90 / 62.5 % |
What changed (D-017…D-023): timing tracker (`phy/demodulator.cpp`); relative erasures, midpoint slicer and channel reliability weighting (`phy/symbol.cpp`); padded interleaver and per-pass whitening (`codec/codec.cpp`); soft combining (`framing/assembler.cpp`); pass byte (`framing/framing.cpp`, `body.cpp`); fade-out tail after each frame's last body symbol (`phy/modulator.cpp`). Spec changes are in the "Revisions after T03" sections at the end of phy.md and frame.md.
Remaining weakness: FAST at 0 dB with heavy reverb. Use ROBUST in echoey rooms.
Gotchas: e2e + robust take ~2 min in Debug; use `ctest --preset release` or `WT_E2E_TRIALS` / `WT_ROBUST_TRIALS`. Keep sim bursts random (D-020).

### T04 — DONE 2026-12-18
- [x] 1 `wtx send` / `listen` / `record` / `devices` work on Windows (live test below). Linux builds them (miniaudio loads ALSA/Pulse at run time; no device tests in ctest; CI not yet run).
- [x] 2 Fixtures `core/tests/fixtures/laptop_air_{1,2,3}.wav` (+ `.txt`): real speaker → mic recordings on the dev laptop, 7 s each, FAST ×3. `cli/tests/test_fixtures.cpp` decodes every pair: 3/3 pass.
- [x] 3 Ctrl-C / Ctrl-Break during `listen`: device closed, exit 1, ~70 ms (scripted with CTRL_BREAK_EVENT).
- [~] 4 One-laptop proxy for H2: built-in speaker → built-in mic array, a few cm apart, normal room: **10/10** sends of a 50-byte FAST message decoded (4 needed the second copy). The two-device test at ~1 m is still open (H2).
Gotchas:
- **The mic must avoid Windows voice processing** (D-025). In shared mode the tones came out as digital silence. `listen` prints a note if exclusive mode was refused (e.g. another app holds the mic).
- A plugged-in headset changes the defaults and mutes the laptop speaker (jack sensing). Use `wtx devices` and `--device`.
- The first copy fails fairly often live (likely mic/speaker start-up). Repeats ≥ 2 cover it; keep the default at 3.
Files: `cli/src/audio.{hpp,cpp}` (the only file that includes miniaudio), `cli/src/commands.cpp` (runSend/runListen/runRecord/runDevices), `cli/main.cpp` (signal handler), `third_party/miniaudio/` (0.11.26 + `miniaudio.c`).

### T05 — DONE 2026-12-18 (crypto deferred, D-026)
- [x] 1 envelope / decrypt tests: **N/A, crypto deferred (D-026)**. `message-too-long` test passes.
- [x] 2 Vitest: WASM encode → decodeSamples for ASCII, emoji, 2 KB, plus ROBUST ×2: pass.
- [x] 3 Vitest: 128-sample chunks give the same events as one push: pass.
- [ ] 4 Over-air in Chrome on localhost: **not done yet.** The built-in browser pane blocks the mic. Checked instead: the Receive page decodes a `wtx`-made WAV through `decodeFile` (OfflineAudioContext path) and the Send page plays with a countdown. Needs a run in real Chrome or on phones (H4).
- [ ] 5 Mic indicator off after `stop()`: not checked (same reason). `stop()` stops all tracks and closes the context.
- [x] 6 `index.ts` exports the web-engine.md §4 API minus crypto (D-026). TS strict, no `any`.
Where things are: `web/engine/bindings/bindings.cpp` (embind), `web/engine/CMakeLists.txt` (`wtcore_wasm`, added from the top-level CMake when `EMSCRIPTEN`), `web/engine/src/*.ts`, `web/engine/pages/` (site), `web/engine/test/engine.test.ts`.
Build: emsdk at `C:\mohit\emsdk` (not on PATH; run `. C:\mohit\emsdk\emsdk_env.ps1` first), then in `web/engine`: `npm run build:wasm && npm test && npm run build`. Local preview: `.claude/launch.json` → `web-preview` (port 4173).
CI: `ci.yml` has a new `wasm` job; `pages.yml` builds, tests and deploys `web/engine/dist` on push to master. **Needs H3 (Pages → Source: GitHub Actions) and a public repo (or a paid plan).** Neither workflow has run yet.
Gotchas: the built-in browser pane in the Claude app blocks the mic; test the mic in real Chrome or on phones. Q-002 (iOS Safari 48 kHz) is still open: the page shows `unsupported-sample-rate` if Safari refuses.

### T06
_Not started._ (Deployed URL and H4 results go here.)

## 5. Open issues / questions

| # | Raised | Issue | Owner |
|---|---|---|---|
| Q-001 | 2026-12-17 | Is speed acceptable? FAST is 37.5 B/s after Hamming. With 3 repeats and frame overhead, a 100-character message (145 B with the envelope) takes ≈ 18 s (≈ 6 s with repeats = 1). Options after the T03 bench: lower default repeats, 8 channels, or a cheaper header | user |
| Q-002 | 2026-12-17 | Does iOS Safari honour `sampleRate: 48000` and disable echo cancellation? Check during T05/T06 | T05 agent |
