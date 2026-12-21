# Fan Array Protocol v1 draft

_Status: software draft, not a released or electrically validated bus standard._

> **Implementation status (2026-12-21):** this node fanbus protocol is a specification only. No branch implements it: the COBS codec, `sim/fanbus.py` and their tests were added in `a08ef9b` and removed in `b8b685b`. The implemented hub transport is the fixed 64-byte, non-COBS [fan-hub SPI protocol](FAN_HUB_SPI_PROTOCOL.md) (`components/fan_hub_spi/`). Do not cite this document as tested behaviour.

## Stream framing

Protocol v1 uses a delimiter-framed byte stream intended for UART and, provisionally, half-duplex RS-485.

1. Construct the decoded frame described below.
2. Append a little-endian CRC-16/CCITT-FALSE.
3. COBS-encode the complete frame.
4. Append one zero byte (0x00) as the packet delimiter.

The receiver accumulates bytes up to the delimiter, rejects empty or overlong frames, COBS-decodes, checks exact length, checks protocol version, then verifies the CRC. A malformed frame is discarded; it must not mutate the node's state.

## Decoded frame

All multibyte integers are little-endian.

| Offset | Size | Field | Meaning |
|---:|---:|---|---|
| 0 | 1 | version | 1 |
| 1 | 1 | type | Message type |
| 2 | 1 | source | Sender address |
| 3 | 1 | destination | Receiver address |
| 4 | 2 | sequence | Request/response correlation number |
| 6 | 1 | payload_length | 0–32 bytes |
| 7 | N | payload | Message-specific |
| 7+N | 2 | CRC | CRC-16 over bytes 0 through 6+N |

The maximum decoded frame is 41 bytes, maximum COBS body is 42 bytes, and maximum wire frame including delimiter is 43 bytes.

CRC parameters: CRC-16/CCITT-FALSE, polynomial 0x1021, initial value 0xFFFF, no reflection, xor-out 0x0000. The check value for ASCII 123456789 is 0x29B1.

Addressing: master 0; node unicast 1–254; broadcast 255. Responses are always unicast. A node must ignore frames not addressed to it, except broadcast operations explicitly defined as non-response operations in a later revision.

## Message types

| Request | Value | Response | Value | Purpose |
|---|---:|---|---:|---|
| PING | 0x01 | PONG | 0x81 | Version and capability handshake |
| SET_PWM | 0x02 | SET_PWM_ACK | 0x82 | Set one local PWM zone |
| GET_STATUS | 0x03 | STATUS | 0x83 | Read one zone's applied state and measurements |
| HEARTBEAT | 0x04 | HEARTBEAT_ACK | 0x84 | Refresh node communications watchdog |
| ERROR | — | ERROR | 0xFF | Rejected request / unsupported operation |

Responses echo the request sequence. The master matches responses by source address, response type, and sequence. Duplicate or stale responses must not be accepted as completion of a newer request.

## Payloads

### PING / PONG

PING has an empty payload. PONG has exactly 7 bytes:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | pwm_zone_count |
| 1 | 1 | tach_channel_count |
| 2 | 1 | temperature_channel_count |
| 3 | 2 | capability_flags |
| 5 | 2 | watchdog_timeout_ms |

Capability bits are reserved until defined. A receiver must ignore unknown bits and reject impossible lengths.

### SET_PWM / SET_PWM_ACK

SET_PWM payload is 3 bytes: zone index (u8), requested duty in basis points (u16, 0–10000). The unit is a normalized software request only; the physical meaning, polarity, frequency, and electrical output are fan- and hardware-specific.

SET_PWM_ACK payload is 4 bytes: zone index (u8), applied duty basis points (u16), result code (u8). Result code 0 means accepted. A nonzero result means the requested value was not applied. The master must not equate a transmitted command with an applied setpoint.

### GET_STATUS / STATUS

GET_STATUS payload is one byte: zone index.

STATUS payload is 9 bytes:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 1 | zone index |
| 1 | 2 | applied duty basis points |
| 3 | 4 | measured RPM |
| 7 | 2 | status flags |

Status flag bit 0 indicates communications-watchdog fallback. Other bits are reserved in this draft. Temperature, voltage, current, tach validity, and detailed fault registers will be added only with defined units and node capability semantics.

### HEARTBEAT / HEARTBEAT_ACK

Both payloads are empty. HEARTBEAT is unicast in v1 so that response collisions cannot occur. The node clears its communications-loss condition only after receiving a valid master heartbeat. The fallback duty profile is provisioned locally and is not supplied by the desktop host.

### ERROR

ERROR payload is two bytes: error code, rejected request type. Initial error codes: 1 unsupported message; 2 invalid payload; 3 invalid zone; 4 out-of-range value. Additional codes require a protocol revision.

## Timing and recovery

The master is the only bus initiator. A node responds only to a valid addressed request. The master must bound each response wait and retry count, maintain independent per-node health, and avoid retry storms. Sequence numbers wrap modulo 65536.

The node watchdog timeout and fallback profile are local configuration. Loss of the master must not stop local PWM generation. The protocol draft does not prescribe a universal safe duty because the electrical behavior and safe operating range depend on the actual fan.

## Security

CRC detects accidental corruption; it does not authenticate a sender or prevent replay. Do not expose this unauthenticated control bus to untrusted networks. Secure firmware update and authenticated configuration are outside v1.
