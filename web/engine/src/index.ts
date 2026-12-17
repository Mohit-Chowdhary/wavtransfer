// Public API of the web engine (web-engine.md section 4, minus crypto per D-026).
import { fileTo48kMono, openMic, play } from "./audio";
import { loadWasm, type RawEvent, type WasmModule } from "./wasm";
import {
  EngineError,
  type Engine,
  type ListenHandlers,
  type ListenSession,
  type Playback,
  type TxOptions,
} from "./types";

export {
  EngineError,
  TONE_HZ,
  type Engine,
  type EngineErrorKind,
  type ListenHandlers,
  type ListenSession,
  type Mode,
  type Playback,
  type RxStatus,
  type ToneLevels,
  type TxOptions,
} from "./types";

const enc = new TextEncoder();
const dec = new TextDecoder();

function checkedBytes(m: WasmModule, text: string): Uint8Array {
  const bytes = enc.encode(text);
  if (bytes.length === 0) throw new EngineError("empty-message");
  if (bytes.length > m.maxMessageBytes) {
    throw new EngineError("message-too-long", `${bytes.length} > ${m.maxMessageBytes} bytes`);
  }
  return bytes;
}

function modeNum(o: TxOptions): number {
  return o.mode === "robust" ? 1 : 0;
}

function repeats(o: TxOptions): number {
  const r = Math.round(o.repeats);
  return Number.isFinite(r) ? Math.min(8, Math.max(1, r)) : 3;
}

function eventsToStatus(ev: RawEvent, h: ListenHandlers): void {
  switch (ev.kind) {
    case "sync":
      h.onStatus({ state: "sync" });
      break;
    case "frame-ok":
    case "frame-bad":
      h.onStatus({ state: "frame", seq: ev.seq, total: ev.total, ok: ev.kind === "frame-ok" });
      break;
    case "complete":
      h.onStatus({ state: "complete" });
      if (ev.message) h.onMessage(dec.decode(ev.message), new Date());
      break;
  }
}

export async function createEngine(): Promise<Engine> {
  const m = await loadWasm();

  const decodeSamples = async (samples: Float32Array): Promise<string[]> => {
    const rx = new m.Receiver();
    try {
      const out: string[] = [];
      for (let i = 0; i < samples.length; i += 48000) {
        rx.push(samples.subarray(i, i + 48000));
        for (const ev of rx.drain()) {
          if (ev.kind === "complete" && ev.message) out.push(dec.decode(ev.message));
        }
      }
      return out;
    } finally {
      rx.delete();
    }
  };

  return {
    estimateSeconds(text, opts) {
      const n = enc.encode(text).length;
      if (n === 0 || n > m.maxMessageBytes) return 0;
      return m.estimateDuration(n, modeNum(opts), repeats(opts));
    },

    async transmit(text, opts): Promise<Playback> {
      const samples = m.encode(checkedBytes(m, text), modeNum(opts), repeats(opts));
      return play(samples);
    },

    async listen(h): Promise<ListenSession> {
      const rx = new m.Receiver();
      let cap;
      try {
        cap = await openMic((chunk) => {
          rx.push(chunk);
          for (const ev of rx.drain()) eventsToStatus(ev, h);
        }, h.onLevels);
      } catch (e) {
        rx.delete();
        throw e;
      }
      h.onStatus({ state: "listening" });
      let stopped = false;
      return {
        stop: async () => {
          if (stopped) return;
          stopped = true;
          await cap.stop();
          rx.delete();
        },
      };
    },

    decodeSamples,

    async decodeFile(file) {
      return decodeSamples(await fileTo48kMono(file));
    },
  };
}
