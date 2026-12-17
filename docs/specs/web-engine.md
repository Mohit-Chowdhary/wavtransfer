# Web engine spec (WASM + crypto + audio I/O, no UI)

Status: **v1**. **D-026: crypto is deferred.** The shipped API drops the `passphrase` arguments and `decrypt-failed`, and adds `empty-message`; §3 applies again once crypto returns. The site lives in `pages/` instead of `harness.html`. Package: `web/engine` (TypeScript, ES modules). The UI (`web/app`) may import **only** from `web/engine/src/index.ts`.

## 1. Layout

```
web/engine/
  bindings/bindings.cpp     → embind wrapper over wavtransfer.hpp (nothing else)
  src/index.ts              → public API (the only export surface)
  src/wasm.ts               → loads the Emscripten module (ES6, MODULARIZE)
  src/crypto.ts             → envelope seal/open (WebCrypto)
  src/audio.ts              → playback + mic capture + levels
  src/capture-worklet.ts    → AudioWorkletProcessor posting mic chunks
  src/types.ts
  src/wasm/                 → build output wtcore.js/.wasm (gitignored; built by `npm run build:wasm`)
  test/*.test.ts            → Vitest (Node)
  harness.html              → bare unstyled manual test page (NOT the product UI)
  package.json, tsconfig.json (strict), vitest.config.ts
```

The WASM build uses CMake preset `wasm` (Emscripten toolchain) with target `wtcore_wasm`. `npm run build:wasm` invokes it and copies the outputs into `src/wasm/`.

## 2. Embind surface (bindings.cpp)

```
encode(bytes: Uint8Array, mode: number, repeats: number): Float32Array
estimateDuration(nBytes: number, mode: number, repeats: number): number
class Receiver { constructor(); push(samples: Float32Array): void; drain(): RxEventJS[]; reset(): void; delete(): void }
RxEventJS = { kind: "sync" | "frame-ok" | "frame-bad" | "complete", seq: number, total: number, message?: Uint8Array }
```

## 3. Crypto envelope (WebCrypto, AES-256-GCM)

```
envelope = 0x01 (version) ‖ salt[16] ‖ iv[12] ‖ ciphertext‖tag[16]
key      = PBKDF2-HMAC-SHA256(passphrase UTF-8, salt, 600 000 iterations) → 256-bit AES-GCM key
plaintext = UTF-8 text
```

- Salt and IV come from `crypto.getRandomValues` for every message. Overhead is 45 bytes.
- `open()` throws `EngineError('decrypt-failed')` on a bad tag, a wrong version, or a short input.
- Max text = `kMaxMessageBytes − 45` bytes of UTF-8. Longer → `EngineError('message-too-long')`.
- The hand-written AES in `legacy/` is **not** used.

## 4. Public API (`src/index.ts`)

```ts
export type Mode = "fast" | "robust";
export type EngineErrorKind = "insecure-context" | "mic-denied" | "unsupported-sample-rate"
  | "decrypt-failed" | "message-too-long" | "wasm-load";
export class EngineError extends Error { kind: EngineErrorKind }

export interface TxOptions { mode: Mode; repeats: number }           // repeats 1..8, default 3
export interface ToneLevels { tones: Float32Array /*12: ch0 f0, ch0 f1, ch1 f0, …*/; rms: number } // all 0..1
export type RxStatus =
  | { state: "listening" }
  | { state: "sync" }
  | { state: "frame"; seq: number; total: number; ok: boolean }
  | { state: "complete" };

export interface ListenHandlers {
  onStatus(s: RxStatus): void;
  onMessage(text: string, receivedAt: Date): void;
  onError(e: EngineError): void;     // decrypt-failed is reported here; listening continues
  onLevels?(l: ToneLevels): void;    // ~30 Hz
}
export interface ListenSession { stop(): Promise<void> }
export interface Playback { done: Promise<void>; stop(): void; durationSeconds: number }

export interface Engine {
  estimateSeconds(text: string, opts: TxOptions): number;
  transmit(text: string, passphrase: string, opts: TxOptions): Promise<Playback>;
  listen(passphrase: string, h: ListenHandlers): Promise<ListenSession>;  // mic opens ONLY here
  decodeSamples(samples48k: Float32Array, passphrase: string): Promise<string[]>; // Node-testable
  decodeFile(file: Blob, passphrase: string): Promise<string[]>;           // browser: resample → decodeSamples
}
export function createEngine(): Promise<Engine>;
```

## 5. Audio rules

- **Secure context required.** If `!window.isSecureContext`, `listen` throws `insecure-context`. That happens on plain-HTTP non-localhost pages.
- Create the AudioContext with `{ sampleRate: 48000 }`. If the resulting `sampleRate !== 48000`, throw `unsupported-sample-rate`.
- Mic constraints: `{ echoCancellation: false, noiseSuppression: false, autoGainControl: false, channelCount: 1 }`. **This is critical**: browser speech processing destroys FSK tones.
- Capture: MediaStreamSource → AudioWorkletNode(`wt-capture`), which posts 2048-sample Float32Array batches to the main thread → `Receiver.push`. Drain events after each push.
- Levels: an AnalyserNode (fftSize 4096) on the same source. Each of the 12 tone magnitudes is normalized to 0..1 against −90..−20 dBFS.
- `stop()` stops all tracks, closes the context, deletes the Receiver. Nothing may keep the mic open after `stop()`.
- Transmit: an AudioBufferSourceNode at 48 kHz. `Playback.stop()` stops it immediately.
- `decodeFile`: `decodeAudioData` through `OfflineAudioContext(1, n, 48000)` to resample, downmix to mono, then `decodeSamples`.
