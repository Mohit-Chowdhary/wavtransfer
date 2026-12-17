export type Mode = "fast" | "robust";

export type EngineErrorKind =
  | "insecure-context"
  | "mic-denied"
  | "unsupported-sample-rate"
  | "message-too-long"
  | "empty-message"
  | "wasm-load";

export class EngineError extends Error {
  readonly kind: EngineErrorKind;
  constructor(kind: EngineErrorKind, message?: string) {
    super(message ?? kind);
    this.name = "EngineError";
    this.kind = kind;
  }
}

export interface TxOptions {
  mode: Mode;
  repeats: number; // 1..8, default 3
}

/** 12 tone magnitudes (ch0 f0, ch0 f1, ch1 f0, ...) and the input rms, all 0..1. */
export interface ToneLevels {
  tones: Float32Array;
  rms: number;
}

export type RxStatus =
  | { state: "listening" }
  | { state: "sync" }
  | { state: "frame"; seq: number; total: number; ok: boolean }
  | { state: "complete" };

export interface ListenHandlers {
  onStatus(s: RxStatus): void;
  onMessage(text: string, receivedAt: Date): void;
  onError(e: EngineError): void;
  onLevels?(l: ToneLevels): void; // ~30 Hz
}

export interface ListenSession {
  stop(): Promise<void>;
}

export interface Playback {
  done: Promise<void>;
  stop(): void;
  durationSeconds: number;
}

export interface Engine {
  estimateSeconds(text: string, opts: TxOptions): number;
  transmit(text: string, opts: TxOptions): Promise<Playback>;
  listen(h: ListenHandlers): Promise<ListenSession>; // mic opens ONLY here
  decodeSamples(samples48k: Float32Array): Promise<string[]>;
  decodeFile(file: Blob): Promise<string[]>;
}

/** Tone frequencies in Hz, same order as ToneLevels.tones (phy params.hpp kF0/kF1). */
export const TONE_HZ: readonly number[] = [
  1500, 2000, 2750, 3250, 4000, 4500, 5250, 5750, 6500, 7000, 7750, 8250,
];
