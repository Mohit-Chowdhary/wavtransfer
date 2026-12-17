# PHY spec: the acoustic signal

Status: **v1**. All constants here belong in `core/src/phy/params.hpp`, with these exact names and values.

## 1. Global parameters

| Name | Value | Notes |
|---|---|---|
| `kSampleRate` | 48000 Hz | The web AudioContext is requested at 48 kHz; the CLI writes 48 kHz WAV |
| `kChannels` | 6 | Parallel binary-FSK channels, each in its own band |
| `kToneAmp` | 0.15 | Per-tone amplitude; 6 tones → peak ≤ 0.9 |
| `kChirpAmp` | 0.8 | Preamble amplitude |

## 2. Band plan (separate band per channel, guard bands between)

Channel `k` (0..5): `f0 = 1500 + 1250·k` Hz (bit 0), `f1 = f0 + 500` Hz (bit 1).

| ch | f0 (bit 0) | f1 (bit 1) | guard to next channel |
|---|---|---|---|
| 0 | 1500 | 2000 | 750 Hz |
| 1 | 2750 | 3250 | 750 Hz |
| 2 | 4000 | 4500 | 750 Hz |
| 3 | 5250 | 5750 | 750 Hz |
| 4 | 6500 | 7000 | 750 Hz |
| 5 | 7750 | 8250 | n/a |

All tones are integer multiples of 125 Hz, so each completes a whole number of cycles in both modes' analysis windows. That makes the tones orthogonal.

**Why this plan:**
- 500 Hz between a channel's two tones is 4 bins in FAST and 8 bins in ROBUST.
- Doppler from hand motion (≤ 3 m/s → ≤ 0.9 % → ≤ 75 Hz at 8.25 kHz) stays inside the ±half-bin search plus Hann main lobe.
- The 750 Hz guard bands stop leakage from crossing between channels.
- The band avoids very low frequencies (room noise) and stays below ~9 kHz, which cheap phone and laptop speakers and mics reproduce.

## 3. Modes and symbol timing

| Mode | Symbol `Ts` | Guard `G` (ignored by receiver) | Analysis window `W` | Bin resolution | Raw rate |
|---|---|---|---|---|---|
| FAST (0) | 480 smp (10 ms) | 96 smp (2 ms) | 384 smp (8 ms) | 125 Hz | 600 bit/s |
| ROBUST (1) | 960 smp (20 ms) | 192 smp (4 ms) | 768 smp (16 ms) | 62.5 Hz | 300 bit/s |

The guard `G` sits at the **start** of each symbol. It absorbs the frequency transition and the echo tail of the previous symbol (room reverb). The receiver analyses only samples `[symStart + G, symStart + G + W)`.

**Training and header are always sent in ROBUST.** The body uses the mode written in the header.

## 4. Modulation: continuous-phase FSK (CPFSK)

- Each channel `k` keeps a phase accumulator `φ_k`. Per sample: `out += kToneAmp · sin(φ_k)`, then `φ_k += 2π·f/Fs`. Here `f` is `f0` or `f1` for the current symbol.
- Changing tone at a symbol boundary **never resets the phase**, so there are no clicks or discontinuities. Phases reset to 0 at the start of each frame's training section.
- Bit mapping: coded bit stream index `i` goes to symbol `⌊i/6⌋`, channel `i mod 6`. Bit 1 (soft +1) → `f1`, bit 0 (soft −1) → `f0`. The final symbol is padded with 0-bits; the receiver ignores them.

## 5. Frame on air

```
[lead-in silence 2400 smp, first frame only]
per frame:
  [preamble chirp 4800][gap 480][training 3×ROBUST][header ROBUST symbols][body symbols in frame mode][inter-frame gap 2400]
[trailing silence 2400 smp]
```

- **Preamble**: linear chirp from 1000 Hz to 9000 Hz over 4800 samples (100 ms), amplitude `kChirpAmp`, with a Tukey(α = 0.1) envelope.
- **Training** (3 ROBUST symbols):
  - T0: all six `f0` tones.
  - T1: all six `f1` tones.
  - T2: silence.
- **Header**: 8 bytes → 128 coded bits (frame.md) → `⌈128/6⌉ = 22` ROBUST symbols (440 ms).
- **Body**: `len + 4` bytes → `16·(len+4)` coded bits → `⌈16·(len+4)/6⌉` symbols in the frame mode.
- **Fades**: 10 ms raised-cosine fade-in at the very start and fade-out at the very end of the whole transmission. Symbols themselves are not amplitude-shaped.

Reference sizes (a full 64-byte frame):
- FAST: 4800 + 480 + 2880 + 21120 + 182·480 + 2400 = 119 040 samples ≈ **2.48 s**.
- ROBUST: 4800 + 480 + 2880 + 21120 + 182·960 + 2400 = 206 400 samples ≈ **4.30 s**.

`estimateDurationSeconds` must use exactly these formulas.

## 6. Receiver (streaming demodulator)

States: `SEARCH → TRAIN → HEADER → BODY → SEARCH`.

### 6.1 Sync (SEARCH)
- Normalized cross-correlation of the input with the chirp template. Use FFT overlap-save with kissfft, block 16384: `ρ(t) = Σ x·c / (‖c‖·‖x_t‖)`.
- Detection: `ρ ≥ kSyncThreshold = 0.35`. Then keep scanning the next 480 samples and take the **maximum** as the chirp start `p`. Emit `SyncFound`.
- Then the training starts at `p + 4800 + 480`.
- Buffering: keep at most ~2 s of history. Never grow without bound.

### 6.2 Tone energy
- For each analysis window: apply a Hann window, then Goertzel at `f`, `f − δ` and `f + δ`, with `δ = Fs/(2W)` (half a bin).
- `E(f)` = the maximum of the three. That gives Doppler and clock-offset tolerance.

### 6.3 Training (T03: mandatory; T02: may ignore and use unity gains)
- `g_k0 = E(f_k0)` measured in T0, `g_k1 = E(f_k1)` measured in T1.
- `N_k0 = E(f_k0)` and `N_k1 = E(f_k1)` measured in T2: the noise floor per tone.
- If any `g` ≤ 4·N for that tone, the channel is unusable: all its soft values in this frame are 0 (erasure).

### 6.4 Soft value per channel per symbol
```
e0 = E(f0)/g0,  e1 = E(f1)/g1
c  = (e1 − e0) / (e1 + e0 + 1e-12)          ∈ [−1, +1]
if E(f0) < 4·N0 and E(f1) < 4·N1: c = 0    (erasure, from T03)
```
These soft values go to `codec::decodeBlock`.

### 6.5 After the header
- Framing parses the header. If its CRC fails, go back to SEARCH.
- Otherwise the demodulator reads `⌈16·(len+4)/6⌉` body symbols in the header's mode, hands them to framing, and returns to SEARCH.

### 6.6 Clock drift
Sender and receiver sample clocks may differ by ±200 ppm. That is ≤ 0.9 ms over a ROBUST frame, which is inside `G`. v1 does no timing tracking. If measurements disagree, log it in STATE.md.

## 7. Tunable constants (may change through a STATE.md decision)

`kSyncThreshold = 0.35`, erasure factor `4`, gap lengths. Everything else is part of the on-air format and is frozen in v1.

## 8. Revisions after T03 (authoritative where they differ from the sections above)

- **Header** = 136 coded bits → 23 ROBUST symbols (D-019). Frame sizes: FAST 64-byte frame = 120 000 samples (+ body bits now `codec::codedBits(len+4)`).
- **Window placement and timing tracking (D-017):** window = `[symStart + G/2, symStart + G/2 + W)`. Early/late windows shifted by ±G/2 are measured too. Contrast = mean over channels of |e1−e0|/(e1+e0). `d = (early−late)/(early+late)`, `err = −d·G/2`. `ratio += 0.02·err/Ts` (clamped ±1 %), `next += Ts·(1+ratio) + 0.3·err`. No tracking on the silent T2 symbol.
- **Calibration and erasures (D-018):** replaces §6.3–6.4's noise-floor rule. `g0` from T0, `g1` from T1 (T2 unused). If one training symbol's total is < 0.1× the other's, copy the stronger one's gains. A channel is dead if `min(g0,g1) < 0.01 × median`. Per symbol, erase if `e0/g0 + e1/g1 < 0.1`.
- **After a header/body is collected (D-019):** per channel, subtract the midpoint of the mean positive and mean negative soft value (≥ 4 each side), then multiply by reliability `m/(var+0.01)` normalised to the best channel.
- **Frame end:** the last body symbol's tones ring on for 480 samples under a raised-cosine fade inside the inter-frame gap (no fade on data).
- `kSyncThreshold = 0.25` (D-023).
