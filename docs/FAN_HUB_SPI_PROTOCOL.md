# Fan-hub SPI application protocol

_Status: V1 frame contract frozen. Portable codec and command/lease dispatcher implemented; strict native tests pass in CI runs #57–#60. The V1 I2SPI READY signaling design is selected and documented; ESP32-S3 SPI-slave transport, selector firmware and physical validation remain unimplemented._

## 1. Scope and layering

This protocol carries supervisory commands and telemetry between the Master Router's I2SPI host and one selected fan hub. I2SPI v3 remains responsible for selector addressing and chip-select gating. The fan-hub protocol defines the application frame only.

One selected target represents one fan-hub MCU, initially controlling four local fans. Each hub owns its 1 kHz RPM/phase loops, tach acquisition and safety policy. The router sends bounded targets/profiles and reads lower-rate telemetry; it never streams PWM edges or raw tach events.

## 2. SPI transaction and response turnaround

V1 uses an explicit two-phase request/response exchange. It does **not** assume that an SPI slave can calculate a response while the bytes of the request are still clocking.

1. Before every SPI transfer, the router reads the selected fan-hub selector's four-byte I2SPI identity block. The fan-hub selector must advertise `SPI_READY_SUPPORTED` in status bit 5 and report `SPI_TRANSACTION_READY` in status bit 4. A node without the capability is not a conforming fan-hub target.
2. With no request outstanding, READY authorizes one request transaction: the router asserts the selected hub's CS and clocks exactly 64 request bytes on MOSI. MISO during this request phase is ignored.
3. The router deasserts CS. The ESP32-S3 completion path lowers READY; Core 0 validates and processes the request, prepares one complete 64-byte response, queues the response transaction, and raises READY only after `spi_slave_queue_trans()` succeeds.
4. While waiting for READY, the router keeps CS_STROBE high and re-reads I2SPI identity status. It does not use a fixed turnaround delay and does not clock speculative poll transactions.
5. Once READY is high while the router has a request outstanding, it authorizes the separate 64-byte read/poll transaction. The router transmits 64 zero bytes; the hub returns the queued response on MISO.
6. After the response transaction completes, READY is lowered; the hub queues its next receive descriptor and raises READY again. The router validates the response before issuing a different request.

The ESP32-S3 transport uses a one-slot transaction queue for the first implementation: the next descriptor is either the request receiver or the response transmitter, never an unbounded pipeline of stale dummy buffers. READY means that exactly one complete transaction descriptor is queued. The router's protocol state determines whether it should send a request or a response poll. Only one application request may be outstanding per hub.

An all-zero 64-byte MOSI transfer is reserved as a response poll and is not a valid request frame. The host must not interpret arbitrary MISO bytes during a request phase as a response. Every accepted request has one sequence number; the terminal response echoes that sequence and opcode. Transport retry of the same request must be idempotent.

A frame that passes framing/CRC checks but contains an invalid operation or payload receives the endpoint's defined error response. A frame that cannot be safely decoded (for example, bad magic, unsupported version or CRC failure) must not mutate state; the transport may drop it and re-arm the receive slot, causing the router's response deadline to expire. The router must retry only under its bounded transport policy and must validate the matching sequence/opcode/CRC.

The local READY trace and selector status extension are specified in [I2SPI_INTEGRATION.md](I2SPI_INTEGRATION.md). READY is a transaction-queue handshake, not a global hub-ready/fan-running signal. It does not add a conductor to the standard I2SPI cable.

The portable codec and endpoint do not themselves prove the ESP-IDF peripheral's callback timing, queue ownership or response-buffer handoff. Those remain transport tests.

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
| 0x03 | SET_TARGETS | Router → hub | Bounded per-channel RPM targets; phase targets remain local-only in the first endpoint |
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

### 4.1 Implemented V1 payload schemas

All offsets below are relative to the payload (frame byte 12). Multi-byte values are
little-endian. The response status byte is included in the listed response length.

**Capability flags returned by HELLO** (only capabilities actually implemented by the
running endpoint may be set):

| Bit | Mask | Capability |
|---:|---:|---|
| 0 | 0x01 | SET_TARGETS |
| 1 | 0x02 | FINITE_LEASE |
| 2 | 0x04 | TIME_EXCHANGE |
| 3 | 0x08 | GET_STATUS |
| 4 | 0x10 | SET_PROFILE (reserved; not implemented) |
| 5 | 0x20 | SCHEDULED_APPLY (reserved; not implemented) |
| 6 | 0x40 | GET_FAULT_LOG (reserved; not implemented) |

The current portable endpoint rejects configuration that advertises the reserved capabilities.
SET_TARGETS also requires FINITE_LEASE and characterized nonzero min/max RPM bounds for
every configured channel. A hub must not advertise capabilities it cannot execute.

**HELLO (0x01)** — request length 0; response length 39:

| Payload offset | Width | Field |
|---:|---:|---|
| 0 | 1 | Status = OK |
| 1 | 8 | Hub session ID; generated/provided by platform integration and unique per boot |
| 9 | 6 | Base MAC address |
| 15 | 2 | Board-profile ID; 0 means unprovisioned |
| 17 | 4 | Firmware-version scalar; interpreted as an opaque build-defined value in V1 |
| 21 | 1 | Configured fan-channel count (1–4) |
| 22 | 4 | Capability flags |
| 26 | 4 | Minimum accepted lease duration, ms |
| 30 | 4 | Maximum accepted lease duration, ms |
| 34 | 4 | Last accepted mutating sequence (0 if none) |
| 38 | 1 | Last-mutating-sequence valid flag (0 or 1) |

**GET_STATUS (0x02)** — request length 1; response length 24. The request contains the
zero-based channel index. The response is:

| Payload offset | Width | Field |
|---:|---:|---|
| 0 | 1 | Status |
| 1 | 1 | Channel index |
| 2 | 1 | Controller state: OFF=0, STARTING=1, RUNNING=2, RECOVERING=3, TACH_TIMEOUT=4, WATCHDOG=5, UNKNOWN=0xFF |
| 3 | 1 | Validity flags: bit 0 measured RPM valid; bit 1 phase error valid |
| 4 | 2 | Fault flags: bit 0 tach timeout; bit 1 controller watchdog |
| 6 | 4 | Effective target RPM |
| 10 | 4 | Measured RPM (valid only when bit 0 is set) |
| 14 | 2 | Commanded duty, basis points (0–10000) |
| 16 | 4 | Signed phase error, microseconds (valid only when validity bit 1 is set) |
| 20 | 4 | Remaining lease duration, ms (0 when inactive) |

If the integration has no telemetry snapshot, controller state is UNKNOWN and validity flags
are clear; zero-filled measurement fields are not measurements. A target of zero in a
standalone configuration is a local policy value, not a remote emergency-stop mechanism.

**SET_TARGETS (0x03)** — request length 20; response length 2:

| Request offset | Width | Field |
|---:|---:|---|
| 0 | 1 | Nonzero channel mask; only configured channel bits may be set |
| 1 | 3 | Reserved; all zero |
| 4 | 4 × 4 | Four uint32 RPM slots, one per channel, including zero for unselected slots |

Every unselected slot must be zero. The endpoint validates every selected nonzero target
against that channel's locally configured minimum and maximum before changing any channel.
An invalid value rejects the entire update. A selected target of zero releases that channel's
remote override and restores its standalone target; it does not force the fan off. A nonzero
target requires an active finite lease. Response bytes are status and accepted channel mask.

**SET_LEASE (0x05)** — request length 4; response length 6:

| Request offset | Width | Field |
|---:|---:|---|
| 0 | 4 | Duration in milliseconds; zero revokes the lease |

A nonzero duration must be within the HELLO minimum/maximum. A zero duration revokes the
lease and restores standalone targets for all remotely overridden channels. The response is
status, active flag (0/1), and remaining duration in milliseconds. An exact duplicate retry
returns the cached response and does not renew or extend the lease; a renewal requires a new
sequence number.

**TIME_EXCHANGE (0x06)** — request length 8; response length 17. The request contains the
router's monotonic send timestamp (microseconds). The endpoint records the request-received
and response-ready timestamps from its local monotonic clock. The response is status,
hub-received timestamp (t2, uint64 microseconds), and response-ready timestamp (t3, uint64
microseconds). The router retains its own t1 and captures t4 on receipt; sequence matching
pairs the sample. These timestamps are samples for an offset/uncertainty estimator, not a
claim of synchronized clocks.

**NOP (0x00)** has an empty request and a status-only response. In the first endpoint
implementation, SET_PROFILE, PREPARE_APPLY, COMMIT_APPLY, GET_FAULT_LOG and unknown opcodes
return UNSUPPORTED. Phase targets, profile persistence, scheduled commit and fault-log reads
are not yet implemented. No default RPM, phase gain, temperature or current limits are inferred.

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
3. **Portable dispatcher complete:** bounded payload validation, target updates, duplicate response cache, sequence checks, finite lease expiry/revoke and telemetry payloads; strict native tests pass in run #57. **Pending:** ESP-IDF Core 0 SPI-slave driver, queued response-buffer handoff and I2SPI readiness signaling.
4. Pending: Master Router I2SPI selector + SPI host, one-hub bring-up and one-hot MISO verification.
5. Pending: fan-hub-specific QEMU endpoint/model and qtests; the existing ICM-45686 I2SPI model is not a fan endpoint.
6. Pending: one-hub then two-hub hardware validation, including cable loss, lease expiry, telemetry budgets and clock uncertainty.
7. Pending: measured bus utilization and acoustic phase behavior before choosing polling cadence or supported hub count.
