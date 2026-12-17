# UI design spec

Status: **v1 draft**. **Reference images live in `docs/design/reference/` (human task H1).** Where an image and this text disagree, the image wins for visuals and this text wins for behaviour. Log any conflict in STATE.md.

## 1. Product feel

A small, precise **signal instrument**. It should look like a lab tool from a dark room, not a generic SaaS form. Mobile-first: phones are the main receivers.

## 2. Tokens

| Token | Value | Use |
|---|---|---|
| `--bg` | `#0B0D10` | page |
| `--panel` | `#14171C` | cards |
| `--line` | `#252A31` | borders, grid |
| `--text` | `#E6E8EB` | primary text |
| `--muted` | `#8A9099` | secondary text |
| `--tx` | `#FFB020` | sending accent (amber) |
| `--rx` | `#3DD6F5` | receiving accent (cyan) |
| `--ok` | `#4ADE80` | frame ok, decrypted |
| `--bad` | `#FF5C5C` | frame bad, errors |

- Fonts: **Inter** for UI text and **JetBrains Mono** for numbers, frequencies and decoded messages. Self-host both; no third-party font CDN.
- Spacing: 4 px base. Radius 10 px for cards, 999 px for pills and round buttons.

## 3. Layout

- **Header**: wordmark `wavtransfer`, a shared **passphrase** field (with show/hide), and a small lock badge.
- **Mobile (< 900 px)**: a segmented tab bar **Send | Receive**, one panel at a time.
- **Desktop (≥ 900 px)**: the two panels side by side.

## 4. Send panel (amber accent)

- Message textarea with a live byte counter `123 / 16275 B`.
- Mode segmented control **FAST | ROBUST**, with a one-line hint for each.
- Repeats stepper 1–8, default 3.
- Estimated duration `≈ 12.4 s` (from `engine.estimateSeconds`).
- Primary button **Transmit**. It is disabled when the message is empty or the passphrase is empty.
- While transmitting: a progress bar with time remaining, and the button turns into **Stop**.

## 5. Receive panel (cyan accent)

- A large round button **Record & Decrypt**. **The mic is only opened after this click**; nothing listens before. While listening it becomes **Stop**.
- **Bin strip**: the signature visual. 6 channel groups, each with 2 bars (f0, f1), labelled `ch0 … ch5` and their frequencies in mono. Bars are driven by `onLevels`. The stronger bar of each pair glows in `--rx`. There is a visible gap between groups (this mirrors the guard bands).
- A small input level meter (rms).
- **Status timeline**: Listening → Sync → Frames (one dot per frame: grey pending, green ok, red bad and still waiting for a repeat) → Decrypted. It must be announced through `aria-live="polite"`.
- **Messages list**: newest first. Each card shows the message in mono, the time, and a Copy button.
- Collapsible **"Decode a WAV file"** (debug): a file picker that calls `engine.decodeFile`.

## 6. States that must be designed

| State | Behaviour |
|---|---|
| Idle | Default view |
| Requesting mic | Spinner on the Record button |
| Mic denied | Inline explanation and how to allow it |
| Insecure context | Top banner: "Open over HTTPS to use the microphone" |
| Listening | Pulse on the Record button |
| Receiving | Timeline active |
| Decrypt failed | "Wrong passphrase or corrupted message" in `--bad`; listening continues |
| Message too long | Inline under the textarea |
| Transmitting | Progress bar |

## 7. Accessibility and motion

- WCAG AA contrast and a visible focus ring (2 px, `--rx` or `--tx`).
- Every control is reachable by keyboard; the round button has an aria-label.
- `prefers-reduced-motion` turns off the bar easing and the pulse; bars update without animation.
