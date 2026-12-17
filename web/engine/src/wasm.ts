// Loads the Emscripten module (ES6, MODULARIZE, SINGLE_FILE: the .wasm is embedded).
import { EngineError } from "./types";

export interface RawEvent {
  kind: "sync" | "frame-ok" | "frame-bad" | "complete";
  seq: number;
  total: number;
  message?: Uint8Array;
}

export interface WasmReceiver {
  push(samples: Float32Array): void;
  drain(): RawEvent[];
  reset(): void;
  delete(): void;
}

export interface WasmModule {
  encode(bytes: Uint8Array, mode: number, repeats: number): Float32Array<ArrayBuffer>;
  estimateDuration(nBytes: number, mode: number, repeats: number): number;
  maxMessageBytes: number;
  Receiver: new () => WasmReceiver;
}

let cached: Promise<WasmModule> | undefined;

export function loadWasm(): Promise<WasmModule> {
  cached ??= (async () => {
    try {
      // @ts-ignore -- generated file, no types
      const mod = await import("./wasm/wtcore.js");
      const factory = mod.default as () => Promise<WasmModule>;
      return await factory();
    } catch (e) {
      cached = undefined;
      throw new EngineError("wasm-load", `failed to load WASM: ${String(e)}`);
    }
  })();
  return cached;
}
