# Fan-hub SPI application protocol

_Status: protocol design draft v0.1. No wire-compatible byte layout or opcode allocation is frozen._

## 1. Scope

This protocol carries supervisory commands and telemetry between the Master Router's I2SPI host and one selected four-port fan hub. It runs over the shared SPI data wires after I2SPI has selected exactly one hub target.

It is **not** the I2SPI selector protocol. I2SPI v3 continues to handle node/channel addressing and chip-select gating. This protocol handles fan-hub identity, setpoints, status, leases and clock metadata.

It is also **not** the local fan-control loop. Each ESP32-S3 fan hub closes its own 1 kHz RPM/phase loops and owns its tach inputs, thermal/fault policy and fan power.

## 2. Endpoint model

- One I2SPI target represents one fan-hub MCU.
- V1 hub capability: four independent 4-pin fan channels.
- The hub exposes an SPI-slave interface and tri-states MISO while its chip-select is inactive.
- Master Router S3 is the only SPI master and command authority for a wired array.
- Router C5 handles network/UI traffic but never drives fan outputs directly.
- A hub remains locally safe and operational when the SPI cable or Master Router is lost.

A hub may expose more than four fan channels in a later hardware revision, but its capability descriptor—not a hard-coded assumption in the host—must state the supported channel count and features.

## 3. Frame envelope requirements

The eventual wire format must be fixed-length-header or self-describing and must include:
- synchronization/magic value;
- protocol version;
- message type;
- monotonically increasing request sequence;
- payload length;
- payload;
- CRC-16 or stronger frame-integrity check.

All multibyte fields need a specified byte order. Maximum payload size and SPI transaction size must be bounded at compile time. Unknown versions, unknown required message types, malformed lengths, CRC failures and invalid channel indexes must be rejected without mutating controller state.

A SPI full-duplex transaction cannot assume that a response to the current request can be computed before the first byte clocks. The implementation must explicitly choose and test one of:
- a fixed status/ACK snapshot returned while the next request is received; or
- a request transaction followed by a separate response/read transaction.

The choice must be part of the final wire specification, not an implementation accident.

## 4. Required message semantics

| Message | Direction | Required behavior |
|---|---|---|
| HELLO / GET_CAPABILITIES | Router → hub | Return hub identity, hardware/firmware revision, channel count, protocol version and supported features |
| GET_STATUS | Router → hub | Return controller states, tach-valid flags, RPM, commanded duty and available fault/temperature/current readings |
| SET_TARGETS | Router → hub | Set bounded per-fan RPM targets and optional phase targets; do not write raw PWM |
| SET_PROFILE | Router → hub | Select a locally stored, versioned operating profile within the hub's validated limits |
| SET_LEASE | Router → hub | Renew a finite command-authority lease |
| TIME_EXCHANGE | Bidirectional | Capture timestamps needed to estimate hub/master clock offset and uncertainty |
| PREPARE_APPLY | Router → hub | Validate and stage a future target/profile update without applying it yet |
| COMMIT_APPLY | Router → hub | Commit a staged update only when its clock validity and uncertainty checks pass |
| GET_FAULT_LOG | Router → hub | Read latched fault/event history without clearing safety state |
| ACK / ERROR | Hub → router | Identify accepted, rejected, duplicate, stale, busy or unsupported requests |

The final protocol may combine messages for efficiency, but it must preserve these semantics.

## 5. Command validation and idempotency

Every mutating request must carry a sequence number and a bounded validity/lease interval. The hub must:
- reject out-of-range RPM, phase, duty-derived or profile requests;
- reject commands older than the last accepted sequence;
- make exact duplicate requests idempotent;
- reject a conflicting payload reusing an accepted sequence;
- reject malformed or unsupported requests;
- acknowledge the accepted sequence; and
- never clear a local fault latch merely because a new setpoint arrived.

Commands update targets/profile policy only. The local controller determines duty from local tach feedback and safety limits.

## 6. Telemetry contract

For each fan channel, expose separate fields for:
- target RPM;
- measured RPM and validity;
- commanded PWM duty;
- applied PWM duty only if readback/measurement exists;
- controller state;
- phase error and validity;
- tach timeout/stall/recovery state; and
- sensor values with validity and source.

Hub-level telemetry should include:
- hub identity and protocol/firmware version;
- uptime and reset reason;
- command lease remaining;
- clock offset, drift estimate and uncertainty;
- active profile/configuration revision; and
- fault summary and dropped/invalid request counters.

Do not invent temperature/current telemetry when the board lacks those sensors. Do not label simulated or commanded values as measured values.

## 7. Lease and standalone behavior

The Master Router is the remote command authority for an I2SPI-controlled array. It renews a finite lease. If the lease expires, the hub rejects further remote target updates and switches to its locally stored standalone cooling policy. A link loss must never set fan duty to zero as a generic fallback.

The local controller's tach timeout and watchdog remain active independently of the I2SPI transaction task. Local thermal and hardware fault policy has priority over remote targets and acoustic profiles.

## 8. Clocking and scheduled updates

The initial I2SPI fan protocol must support timestamp exchange and report offset uncertainty. The router may schedule a future apply time only if the hub's uncertainty is within the configured budget. A hub must reject an expired, too-near or time-ambiguous commit.

I2SPI v3's CS_STROBE is transaction framing and is not a global fan-sync pulse. High-precision cross-hub mechanical phase control may require a separate FAN_SYNC wire captured by all hubs. See [I2SPI integration](I2SPI_INTEGRATION.md).

## 9. Security boundary

The wired I2SPI path assumes physical access to the cable, not cryptographic trust. The application protocol still needs integrity checks, sequence/replay behavior and a commissioning model. If the Master Router bridges remote network commands into I2SPI, authentication and authorization must be enforced at the Router before commands enter the wired fabric.

## 10. Implementation gates

1. Freeze the SPI transaction response model and byte-level frame layout.
2. Implement a portable host codec and native golden-vector tests.
3. Implement the ESP32-S3 SPI-slave endpoint on the fan hub's Core 0.
4. Implement the Master Router I2SPI selector + SPI host transport.
5. Add a generic fan-hub SPI QEMU model and qtests.
6. Test one hub, then two hubs, including MISO isolation, stale sequence, cable loss and lease expiry.
7. Measure shared-bus throughput and clock uncertainty before choosing polling frequency or maximum hub count.
