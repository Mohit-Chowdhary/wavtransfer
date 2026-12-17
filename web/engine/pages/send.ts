import { createEngine, EngineError, type Mode, type Playback, type TxOptions } from "../src/index";

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const msg = $<HTMLTextAreaElement>("msg");
const mode = $<HTMLSelectElement>("mode");
const reps = $<HTMLInputElement>("repeats");
const go = $<HTMLButtonElement>("go");
const status = $<HTMLSpanElement>("status");
const prog = $<HTMLDivElement>("prog");
const count = $<HTMLSpanElement>("count");
const est = $<HTMLSpanElement>("est");

const engine = await createEngine().catch((e: unknown) => {
  status.textContent = `Could not load the engine: ${String(e)}`;
  status.className = "err";
  throw e;
});

let playing: Playback | undefined;
let raf = 0;
const opts = (): TxOptions => ({ mode: mode.value as Mode, repeats: Number(reps.value) || 3 });

function refresh(): void {
  const n = new TextEncoder().encode(msg.value).length;
  count.textContent = `${n} B`;
  const s = engine.estimateSeconds(msg.value, opts());
  est.textContent = s > 0 ? `≈ ${s.toFixed(1)} s of sound` : "";
  if (!playing) {
    go.textContent = "Transmit";
    go.disabled = n === 0;
  }
}
[msg, mode, reps].forEach((el) => el.addEventListener("input", refresh));
refresh();

go.addEventListener("click", async () => {
  if (playing) {
    playing.stop();
    return;
  }
  status.className = "muted";
  try {
    playing = await engine.transmit(msg.value, opts());
  } catch (e) {
    status.textContent = e instanceof EngineError ? `Error: ${e.kind}` : String(e);
    status.className = "err";
    return;
  }
  const t0 = performance.now();
  const dur = playing.durationSeconds;
  go.textContent = "Stop";
  status.textContent = "Transmitting…";
  const tick = () => {
    const t = (performance.now() - t0) / 1000;
    prog.style.width = `${Math.min(100, (100 * t) / dur)}%`;
    status.textContent = `Transmitting… ${Math.max(0, dur - t).toFixed(1)} s left`;
    raf = requestAnimationFrame(tick);
  };
  tick();
  await playing.done;
  cancelAnimationFrame(raf);
  playing = undefined;
  prog.style.width = "0";
  status.textContent = "Sent.";
  refresh();
});
