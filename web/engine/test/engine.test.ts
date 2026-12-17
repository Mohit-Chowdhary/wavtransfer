import { describe, expect, it } from "vitest";
import { createEngine, EngineError } from "../src/index";
import { loadWasm } from "../src/wasm";

const enc = new TextEncoder();

async function roundTrip(text: string, mode = 0, repeats = 1): Promise<string[]> {
  const m = await loadWasm();
  const samples = m.encode(enc.encode(text), mode, repeats);
  const engine = await createEngine();
  return engine.decodeSamples(samples);
}

describe("wasm encode -> decodeSamples", () => {
  it("ascii", async () => {
    expect(await roundTrip("hello world")).toEqual(["hello world"]);
  });
  it("emoji", async () => {
    expect(await roundTrip("hi 👋🏽 ünïcødé ✓")).toEqual(["hi 👋🏽 ünïcødé ✓"]);
  });
  it("2 KB string", async () => {
    let s = "";
    for (let i = 0; i < 2048; i++) s += String.fromCharCode(32 + ((i * 7) % 95));
    expect(await roundTrip(s)).toEqual([s]);
  });
  it("robust mode with repeats", async () => {
    expect(await roundTrip("robust", 1, 2)).toEqual(["robust"]);
  });
});

describe("receiver chunking", () => {
  it("128-sample chunks give the same events as one push", async () => {
    const m = await loadWasm();
    const samples = m.encode(enc.encode("chunk test message"), 0, 2);
    const one = new m.Receiver();
    one.push(samples);
    const big = one.drain();
    one.delete();
    const small = new m.Receiver();
    const ev = [];
    for (let i = 0; i < samples.length; i += 128) {
      small.push(samples.subarray(i, i + 128));
      ev.push(...small.drain());
    }
    small.delete();
    const strip = (e: { kind: string; seq: number; total: number; message?: Uint8Array }) => ({
      kind: e.kind,
      seq: e.seq,
      total: e.total,
      message: e.message ? Array.from(e.message) : undefined,
    });
    expect(ev.map(strip)).toEqual(big.map(strip));
    expect(big.some((e) => e.kind === "complete")).toBe(true);
  });
});

describe("engine checks", () => {
  it("text over the limit gives message-too-long", async () => {
    const engine = await createEngine();
    const m = await loadWasm();
    const err = await engine
      .transmit("x".repeat(m.maxMessageBytes + 1), { mode: "fast", repeats: 1 })
      .catch((e: unknown) => e);
    expect(err).toBeInstanceOf(EngineError);
    expect((err as EngineError).kind).toBe("message-too-long");
  });
  it("estimateSeconds matches encode length", async () => {
    const engine = await createEngine();
    const m = await loadWasm();
    const n = m.encode(enc.encode("hello"), 0, 3).length;
    expect(engine.estimateSeconds("hello", { mode: "fast", repeats: 3 })).toBeCloseTo(n / 48000, 3);
  });
});
