import { createEngine, EngineError, TONE_HZ, type ListenSession, type RxStatus } from "../src/index";

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const go = $<HTMLButtonElement>("go");
const err = $<HTMLParagraphElement>("err");
const state = $<HTMLElement>("state");
const dots = $<HTMLDivElement>("dots");
const log = $<HTMLOListElement>("log");
const msgs = $<HTMLDivElement>("msgs");
const rms = $<HTMLDivElement>("rms");
const bins = $<HTMLDivElement>("bins");

const bars: HTMLDivElement[] = [];
for (let ch = 0; ch < 6; ch++) {
  const g = document.createElement("div");
  g.className = "grp";
  const pair = document.createElement("div");
  pair.className = "pair";
  for (let k = 0; k < 2; k++) {
    const b = document.createElement("div");
    pair.append(b);
    bars.push(b);
  }
  const label = document.createElement("span");
  label.textContent = `ch${ch} ${(TONE_HZ[2 * ch]! / 1000).toFixed(2)}k`;
  g.append(pair, label);
  bins.append(g);
}

const engine = await createEngine().catch((e: unknown) => {
  err.textContent = `Could not load the engine: ${String(e)}`;
  throw e;
});
go.disabled = false;
go.textContent = "Listen";

const time = () => new Date().toLocaleTimeString();
function addLog(text: string, cls = ""): void {
  const li = document.createElement("li");
  li.textContent = `${time()}  ${text}`;
  li.className = cls;
  log.prepend(li);
}

let total = 0;
function onStatus(s: RxStatus): void {
  switch (s.state) {
    case "listening":
      state.textContent = "listening…";
      addLog("mic open, listening");
      break;
    case "sync":
      state.textContent = "heard a start chirp, reading frame…";
      addLog("sync: start chirp detected");
      break;
    case "frame": {
      if (s.total !== total) {
        total = s.total;
        dots.replaceChildren(...Array.from({ length: total }, () => document.createElement("i")));
      }
      const d = dots.children[s.seq];
      if (d && !d.classList.contains("ok")) d.className = s.ok ? "ok" : "bad";
      state.textContent = `frame ${s.seq + 1}/${s.total} ${s.ok ? "ok" : "damaged, waiting for a repeat"}`;
      addLog(`frame ${s.seq + 1}/${s.total} ${s.ok ? "OK" : "BAD"}`, s.ok ? "ok" : "bad");
      break;
    }
    case "complete":
      state.textContent = "message complete ✓ (still listening)";
      addLog("message complete", "ok");
      break;
  }
}

function showMessage(text: string, at: Date, into: HTMLElement): void {
  const d = document.createElement("div");
  d.className = "msg";
  d.textContent = text;
  const t = document.createElement("div");
  t.className = "muted";
  t.textContent = `${at.toLocaleTimeString()} · ${new TextEncoder().encode(text).length} B`;
  into.prepend(d, t);
}

let session: ListenSession | undefined;
go.addEventListener("click", async () => {
  err.textContent = "";
  if (session) {
    await session.stop();
    session = undefined;
    go.textContent = "Listen";
    state.textContent = "stopped (mic closed)";
    addLog("stopped, mic closed");
    bars.forEach((b) => (b.style.height = "2px"));
    rms.style.width = "0";
    return;
  }
  go.disabled = true;
  go.textContent = "Requesting mic…";
  try {
    session = await engine.listen({
      onStatus,
      onMessage: (text, at) => showMessage(text, at, msgs),
      onError: (e) => (err.textContent = e.message),
      onLevels: (l) => {
        for (let ch = 0; ch < 6; ch++) {
          const a = l.tones[2 * ch] ?? 0;
          const b = l.tones[2 * ch + 1] ?? 0;
          bars[2 * ch]!.style.height = `${Math.max(2, a * 80)}px`;
          bars[2 * ch + 1]!.style.height = `${Math.max(2, b * 80)}px`;
          bars[2 * ch]!.className = a > b && a > 0.35 ? "hot" : "";
          bars[2 * ch + 1]!.className = b > a && b > 0.35 ? "hot" : "";
        }
        rms.style.width = `${Math.min(100, l.rms * 400)}%`;
      },
    });
    go.textContent = "Stop";
  } catch (e) {
    const kind = e instanceof EngineError ? e.kind : "";
    err.textContent =
      kind === "mic-denied"
        ? "Microphone blocked. Allow it in the browser's site settings and try again."
        : kind === "insecure-context"
          ? "Open this page over HTTPS to use the microphone."
          : String(e);
    go.textContent = "Listen";
  } finally {
    go.disabled = false;
  }
});

$<HTMLInputElement>("file").addEventListener("change", async (ev) => {
  const f = (ev.target as HTMLInputElement).files?.[0];
  const out = $<HTMLDivElement>("fileout");
  out.textContent = "decoding…";
  if (!f) return;
  const found = await engine.decodeFile(f);
  out.textContent = found.length ? "" : "no message found";
  found.forEach((t) => showMessage(t, new Date(), out));
});
