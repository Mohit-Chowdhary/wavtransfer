import { CAPTURE_WORKLET_SOURCE } from "./capture-worklet";
import { EngineError, TONE_HZ, type Playback, type ToneLevels } from "./types";

export const SAMPLE_RATE = 48000;

function newContext(): AudioContext {
  const ctx = new AudioContext({ sampleRate: SAMPLE_RATE });
  if (ctx.sampleRate !== SAMPLE_RATE) {
    void ctx.close();
    throw new EngineError("unsupported-sample-rate", `browser gave ${ctx.sampleRate} Hz`);
  }
  return ctx;
}

export async function play(samples: Float32Array<ArrayBuffer>): Promise<Playback> {
  const ctx = newContext();
  await ctx.resume();
  const buf = ctx.createBuffer(1, samples.length, SAMPLE_RATE);
  buf.copyToChannel(samples, 0);
  const src = ctx.createBufferSource();
  src.buffer = buf;
  src.connect(ctx.destination);
  const done = new Promise<void>((resolve) => {
    src.onended = () => {
      void ctx.close();
      resolve();
    };
  });
  src.start();
  return {
    done,
    durationSeconds: samples.length / SAMPLE_RATE,
    stop: () => {
      try {
        src.stop();
      } catch {
        /* already stopped */
      }
    },
  };
}

export interface Capture {
  stop(): Promise<void>;
}

export async function openMic(
  onChunk: (s: Float32Array) => void,
  onLevels?: (l: ToneLevels) => void,
): Promise<Capture> {
  if (!globalThis.isSecureContext) throw new EngineError("insecure-context");
  let stream: MediaStream;
  try {
    stream = await navigator.mediaDevices.getUserMedia({
      audio: {
        echoCancellation: false,
        noiseSuppression: false,
        autoGainControl: false,
        channelCount: 1,
        sampleRate: SAMPLE_RATE,
      },
    });
  } catch (e) {
    throw new EngineError("mic-denied", String(e));
  }
  let ctx: AudioContext;
  try {
    ctx = newContext();
  } catch (e) {
    stream.getTracks().forEach((t) => t.stop());
    throw e;
  }
  const workletUrl = URL.createObjectURL(
    new Blob([CAPTURE_WORKLET_SOURCE], { type: "text/javascript" }),
  );
  await ctx.audioWorklet.addModule(workletUrl);
  URL.revokeObjectURL(workletUrl);
  const source = ctx.createMediaStreamSource(stream);
  const node = new AudioWorkletNode(ctx, "wt-capture", { numberOfOutputs: 0 });
  node.port.onmessage = (ev: MessageEvent<Float32Array>) => onChunk(ev.data);
  source.connect(node);

  let timer: ReturnType<typeof setInterval> | undefined;
  if (onLevels) {
    const an = ctx.createAnalyser();
    an.fftSize = 4096;
    an.smoothingTimeConstant = 0.3;
    source.connect(an);
    const spec = new Float32Array(an.frequencyBinCount);
    const time = new Float32Array(an.fftSize);
    const binHz = SAMPLE_RATE / an.fftSize;
    timer = setInterval(() => {
      an.getFloatFrequencyData(spec);
      an.getFloatTimeDomainData(time);
      const tones = new Float32Array(TONE_HZ.length);
      TONE_HZ.forEach((hz, i) => {
        const db = spec[Math.round(hz / binHz)] ?? -Infinity;
        tones[i] = Math.min(1, Math.max(0, (db + 90) / 70)); // -90..-20 dBFS -> 0..1
      });
      let sum = 0;
      for (const v of time) sum += v * v;
      onLevels({ tones, rms: Math.min(1, Math.sqrt(sum / time.length)) });
    }, 33);
  }

  return {
    stop: async () => {
      if (timer) clearInterval(timer);
      node.port.onmessage = null;
      source.disconnect();
      stream.getTracks().forEach((t) => t.stop());
      await ctx.close();
    },
  };
}

/** Decode any audio file to mono 48 kHz (browser only). */
export async function fileTo48kMono(file: Blob): Promise<Float32Array> {
  const data = await file.arrayBuffer();
  const tmp = new OfflineAudioContext(1, 1, SAMPLE_RATE);
  const decoded = await tmp.decodeAudioData(data);
  const n = Math.ceil(decoded.duration * SAMPLE_RATE);
  const off = new OfflineAudioContext(1, n, SAMPLE_RATE);
  const src = off.createBufferSource();
  src.buffer = decoded;
  src.connect(off.destination); // channel count 1 -> the graph downmixes
  src.start();
  const out = await off.startRendering();
  return out.getChannelData(0);
}
