# Frame & codec spec

Status: **v1**. On-air format version = 1.

## 1. Message → frames

- A message is 1..16 320 bytes (`kMaxMessageBytes = 255·64`). Anything else → `std::invalid_argument`.
- Split it into chunks of at most 64 bytes: `total = ⌈n/64⌉` (1..255). Chunk `seq` holds bytes `[64·seq, min(n, 64·seq+64))`.
- `msg_id`: a random 8-bit value per `encode()` call. Use `std::random_device`; tests may inject a seed through an internal overload.

## 2. Header (8 bytes, always ROBUST)

| Byte | Field |
|---|---|
| 0 | `(version << 4) \| mode`, version = 1, mode 0 = FAST, 1 = ROBUST |
| 1 | `msg_id` |
| 2 | `seq` (0-based) |
| 3 | `total` (1..255) |
| 4 | `payload_len` (1..64) |
| 5 | reserved = 0 |
| 6–7 | CRC-16/CCITT-FALSE over bytes 0..5, big-endian |

A receiver drops a header (FrameBad, seq −1) on CRC failure, on version ≠ 1, or on any out-of-range field.

## 3. Body

`payload (payload_len bytes) ‖ CRC-32 over (header bytes 0..5 ‖ payload)`, CRC big-endian (4 bytes).

Putting header bytes in the CRC ties the body to its header, so a body can never be assembled under the wrong seq.

## 4. CRCs

- CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, xorout 0. Check value for "123456789" = **0x29B1**.
- CRC-32 (ISO-HDLC): poly 0x04C11DB7 reflected, init 0xFFFFFFFF, xorout 0xFFFFFFFF. Check value for "123456789" = **0xCBF43926**.

## 5. Hamming(8,4) extended (SECDED), soft-decoded

- Each byte becomes two nibbles, **high nibble first**. Nibble bits `d1 d2 d3 d4` (d1 = MSB).
- Parity bits:
  - `p1 = d1⊕d2⊕d4`
  - `p2 = d1⊕d3⊕d4`
  - `p3 = d2⊕d3⊕d4`
- Codeword bit order `c0..c7 = [p1, p2, d1, p3, d2, d3, d4, p0]`, where `p0` = XOR of `c0..c6` (overall parity).
- **Soft decode** (maximum likelihood over all 16 codewords): for soft values `s0..s7` ∈ [−1, 1], pick the codeword maximizing `Σ s_j · (2·c_j − 1)`. On a tie, pick the lowest nibble value. A soft value of 0 is an erasure and contributes nothing.

This corrects every single error and many erasure patterns without separate code paths.

## 6. Interleaver (per block)

- A block of `nBytes` bytes has `R = 2·nBytes` codewords. Codeword `r` is row `r`.
- Output is read column-major: `out[j·R + r] = cw[r][j]` for `j = 0..7`.
- Two bits of the same codeword are therefore `R` positions apart, which is ≥ `R/6` symbols on air. A burst wiping several consecutive symbols hits each codeword at most once or twice.
- Header (8 bytes) and body (`len+4` bytes) are separate blocks.

`codec::encodeBlock` = Hamming + interleave → ±1 floats. `codec::decodeBlock` = de-interleave + soft decode.

## 7. Carousel (transmit side)

- Send order is **pass-major**: `for pass in 0..repeats−1: for seq in 0..total−1: frame(seq)`.
- `repeats` is 1..8, default 3. Every copy is bit-identical (same `msg_id`).

## 8. Assembler (receive side)

State is keyed by `(msg_id, seq)`, with at most **4 messages in flight**; when a 5th starts, the oldest is evicted.

1. **Header OK** → tell the demodulator the body length and mode.
2. **Body soft values arrive**:
   - If `(msg_id, seq)` is already good, ignore them.
   - Otherwise decode and check the CRC-32. If it passes, store the bytes and emit `FrameOk{seq,total}`.
   - If it fails, **add** the soft values element-wise to the accumulator for `(msg_id, seq)` (same length only), clamp each sum to [−8, 8], and decode the accumulator. If the CRC now passes, emit `FrameOk`; otherwise emit `FrameBad{seq,total}`.

   This is the "resend + majority vote" mechanism in soft form (chase combining).
3. When every seq `0..total−1` of a `msg_id` is good: concatenate in seq order, emit `MessageComplete`, and remember `msg_id` as completed. Frames of a completed `msg_id` are ignored for the next 60 s of pushed audio, or until `reset()`.

## 9. Required test vectors (T02)

- The CRC check values above.
- Hamming: every nibble 0..15 round-trips. Every single-bit flip is corrected. Any 2 erasures (soft 0) with the other 6 bits correct decode correctly.
- Interleaver: encode → decode identity for 1..68-byte blocks.

## 10. Revisions after T03 (authoritative where they differ from the sections above)

- **Header byte 5 = pass index** 0..7 (was reserved). Parse rejects > 7. The body CRC-32 covers header bytes 0..5 **with byte 5 set to 0** (D-021).
- **Interleaver rows** `R = 2·n + (1 if (2n) % 6 ∈ {0,4} else 3)`, so R % 6 ∈ {1,5}. Padding rows encode nibble 0 and are ignored on decode. Coded bits per block = `8·R` (header: 136) (D-019).
- **Whitening:** after interleaving, multiply by ±1 from a 9-bit LFSR (x⁹+x⁵+1). Seed = `(0x1FF ^ (pass·0x6D)) & 0x1FF` (0 → 0x1FF). Header and body both use the frame's pass. The receiver tries passes 0..7 on the header and keeps the one whose CRC passes and whose byte 5 matches.
- **Combining** happens on descrambled soft values (`codec::descramble`, then `codec::decodeDescrambled`).
