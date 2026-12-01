# Fan-hub SPI application protocol

_Status: V1 wire contract frozen as protocol version 1. Portable codec and native golden-vector tests implemented; ESP32-S3 endpoint and physical transport remain unimplemented._

## 1. Scope and layering

This protocol carries supervisory commands and telemetry between the Master Router's I2SPI host and one selected fan hub. I2SPI v3 remains responsible for selector addressing and chip-select gating. The fan-hub protocol defines the application frame only.

One selected target represents one fan-hub MCU, initially controlling four local fans. Each hub owns its 1 kHz RPM/phase loops, tach acquisition and safety policy. The router sends bounded targets/profiles and reads lower-rate telemetry; it never streams PWM edges or raw tach events.

## 2. SPI transaction and response turnaround

V1 uses an explicit two-phase request/response exchange. It does **not** assume that an SPI slave can calculate a response while the bytes of the request are still clocking.

1. The router asserts the selected hub's CS and clocks exactly 64 request bytes on MOSI. MISO during this request phase is ignored.
2. The router deasserts CS. The hub validates and processes the request, then prepares one complete 64-byte response.
3. The router performs a separate 64-byte read/poll transaction by transmitting 64 zero bytes. The hub returns the prepared response on MISO.
4. If the response status is BUSY, the router may repeat the zero-filled poll, with a bounded retry count/deadline. It must not send a different request until the prior request has reached a terminal response or the transport timeout policy has run.
5. The hub may return BUSY while work is pending. It must never expose a partially updated response buffer.

An all-zero 64-byte MOSI transfer is reserved as a response poll and is not a valid request frame. The host must not interpret arbitrary MISO bytes during a request phase as a response. Each request has one sequence number; the terminal response echoes that sequence and opcode. Transport retry of the same request must be idempotent.

The first endpoint implementation must verify the ESP-IDF SPI-slave DMA/CS behavior and response-buffer handoff. The portable codec does not itself prove the peripheral's turnaround timing.

## 3. Frozen V1 frame layout

Every request and response is exactly 64 bytes. All multi-byte integers are little-endian. The frame is:

| Byte offset | Width | Field | V1 rule |
|---:|---:|---|---|
| 0 | 2 | Magic | ASCII `FH` (0x46, 0x48) |
| 2 | 1 | Version | 1 |
| 3 | 1 | Kind | 1=request, 2=response |
| 4 | 1 | Opcode | Opcode allocation below |
| 5 | 1 | Flags | Must be zero in V1 |
| 6 | 4 | Sequence | Unsigned request sequence; echoed in response |
| 10 | 2 | Payload length | 0–50 bytes |
| 12 | 0–50 | Payload | Defined by opcode; remaining payload area is zero |
| 62 | 2 | CRC | CRC-16/CCITT-FALSE over bytes 0–61, stored little-endian |

CRC-16/CCITT-FALSE parameters: polynomial 0x1021, initial value 0xFFFF, RefIn=false, RefOut=false, XorOut=0x0000. The empty-input CRC is 0xFFFF. Bytes after the declared payload through byte 61 must be zero. V1 decoders reject nonzero reserved flags, nonzero padding, bad magic, unknown version/kind, lengths above 50 and CRC mismatch. Unknown opcode values are syntactically decodable but must receive UNSUPPORTED at the endpoint.

The fixed 64-byte frame avoids variable DMA sizes and bounds every transaction. The portable implementation is in `components/fan_hub_spi/`; the canonical HELLO golden vector is tested in `tests/test_fan_hub_spi.c`.

## 4. Opcode allocation

| Opcode | Name | Direction | Semantics |
|---:|---|---|---|
| 0x00 | NOP | Router → hub | No state change; reserved for explicit no-op/diagnostic use, not response polling |
| 0x01 | HELLO | Router → hub | Hub identity, hardware/firmware revision, channel count and capability bits |
| 0x02 | GET_STATUS | Router → hub | Per-channel state and hub summary |
| 0x03 | SET_TARGETS | Router → hub | Bounded per-channel RPM targets and optional phase targets |
| 0x04 | SET_PROFILE | Router → hub | Select locally stored, versioned operating profile |
| 0x05 | SET_LEASE | Router → hub | Establish or renew finite remote-command lease |
| 0x06 | TIME_EXCHANGE | Router ↔ hub | Timestamp sample for offset/uncertainty estimation |
| 0x07 | PREPARE_APPLY | Router → hub | Validate and stage a future target/profile update |
| 0x08 | COMMIT_APPLY | Router → hub | Commit a staged update if time validity and uncertainty permit |
| 0x09 | GET_FAULT_LOG | Router → hub | Read latched event history without clearing safety state |

Response kind is 2; its opcode and sequence echo the request. Every response payload begins with one status byte:

| Status | Value | Meaning |
|---|---:|---|
| OK | 0 | Request accepted/completed |
| BUSY | 1 | Request is still being processed; poll again |
| BAD_REQUEST | 2 | Invalid request payload or semantic combination |
| UNSUPPORTED | 3 | Unknown opcode or unsupported feature |
| STALE_SEQUENCE | 4 | Sequence older than the last accepted mutating request |
| CONFLICT | 5 | Same sequence reused with different request bytes |
| OUT_OF_RANGE | 6 | A value exceeds validated capability or safety limits |
| NO_LEASE | 7 | Remote command lease absent or expired |
| TIME_INVALID | 8 | Clock estimate/commit time cannot be trusted |
| INTERNAL | 9 | Internal endpoint failure; no controller state mutation |

Opcode-specific payload schemas are versioned alongside the firmware implementation. Until those schemas are implemented, the endpoint must reject unsupported or malformed payloads rather than infer defaults. No guessed RPM, phase, sensor or thermal limits are permitted.

## 5. Sequence, retries and mutation rules

- Sequence is a 32-bit unsigned counter chosen by the router and monotonically advanced for each new request; zero is valid after initialization.
- A response echoes the request sequence and opcode. The router matches both before accepting it.
- The endpoint records the last accepted mutating request and its exact request bytes (or a collision-resistant digest plus all fields needed to disambiguate).
- An exact retry of the most recently accepted request returns the cached terminal response without applying the mutation again.
- Reusing that sequence with different bytes returns CONFLICT. An older sequence returns STALE_SEQUENCE.
- Read-only requests may be retried, but their response still identifies the sequence being serviced.
- Sequence wrap is handled only by a new hub session/HELLO resynchronization; modular ordering across wrap is not assumed in V1.
- Invalid CRC, malformed length, unsupported version/kind, nonzero reserved bytes or out-of-range payload must not mutate fan-control state.

The hub remains the sole authority for local tach feedback, controller state and fault latches. Remote commands update bounded target/profile policy only.

## 6. Lease, telemetry and clock contract

Mutating remote commands require a finite active lease. On expiry, the hub rejects remote target changes and resumes its locally stored standalone cooling policy; link loss must never generically stop fans or force duty to zero. Local tach, watchdog, thermal and hardware fault policy always overrides remote requests.

Status telemetry distinguishes target RPM, measured RPM plus validity, commanded duty, applied duty only where genuinely measured/read back, controller state, phase error plus validity, tach/fault state and sensor values plus source/validity. Unsupported sensors are omitted or marked unavailable, never fabricated.

TIME_EXCHANGE must provide the timestamps needed to estimate offset, drift and uncertainty. PREPARE_APPLY/COMMIT_APPLY must be rejected when the time estimate is stale, uncertain or too close to guarantee safe scheduling. I2SPI CS_STROBE is transaction framing, not FAN_SYNC. A dedicated FAN_SYNC conductor remains a later option if measured software clock discipline misses the acoustic phase budget.

## 7. Security and electrical boundaries

The wired bus assumes physical access, but integrity, replay/sequence handling and commissioning remain required. Network authentication/authorization is enforced by the Master Router before a request reaches I2SPI.

I2SPI's 3.3 V selector VBUS is not fan power. Every hub requires a separately engineered fan supply, current protection and return path. Do not route fan motor current through the I2SPI cable.

## 8. Implementation and verification gates

1. **Complete:** freeze fixed 64-byte frame, byte order, CRC, request/response turnaround, opcode/status allocation and sequence rules.
2. **Complete:** portable C codec and strict native golden-vector, malformed-frame, CRC, length, flags and padding tests.
3. Pending: Core 0 ESP32-S3 SPI-slave endpoint with bounded processing, cached idempotent responses and finite leases.
4. Pending: Master Router I2SPI selector + SPI host, one-hub bring-up and one-hot MISO verification.
5. Pending: fan-hub-specific QEMU endpoint/model and qtests; the existing ICM-45686 I2SPI model is not a fan endpoint.
6. Pending: one-hub then two-hub hardware validation, including cable loss, lease expiry, telemetry budgets and clock uncertainty.
7. Pending: measured bus utilization and acoustic phase behavior before choosing polling cadence or supported hub count.
