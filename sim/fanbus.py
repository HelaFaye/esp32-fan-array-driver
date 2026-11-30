"""Independent Python reference peer and deterministic fan-node model.

This module deliberately implements the wire codec separately from the C firmware.
All RPM and duty values produced here are simulated fixtures, not physical measurements.
"""
from __future__ import annotations

from dataclasses import dataclass
import struct
from typing import Optional

PROTOCOL_VERSION = 1
MASTER_ADDRESS = 0
BROADCAST_ADDRESS = 255
MAX_PAYLOAD = 32
MAX_DECODED_SIZE = 41
MAX_COBS_BODY_SIZE = 42

PING = 0x01
SET_PWM = 0x02
GET_STATUS = 0x03
HEARTBEAT = 0x04
PONG = 0x81
SET_PWM_ACK = 0x82
STATUS = 0x83
HEARTBEAT_ACK = 0x84
ERROR = 0xFF

WATCHDOG_FALLBACK = 1 << 0


@dataclass(frozen=True)
class Frame:
    message_type: int
    source: int
    destination: int
    sequence: int
    payload: bytes = b""
    version: int = PROTOCOL_VERSION


def crc16_ccitt_false(data: bytes) -> int:
    crc = 0xFFFF
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data: bytes) -> bytes:
    output = bytearray([0])
    code_index = 0
    code = 1
    for value in data:
        if value == 0:
            output[code_index] = code
            code_index = len(output)
            output.append(0)
            code = 1
        else:
            output.append(value)
            code += 1
            if code == 0xFF:
                output[code_index] = code
                code_index = len(output)
                output.append(0)
                code = 1
    output[code_index] = code
    return bytes(output)


def cobs_decode(data: bytes) -> bytes:
    if not data:
        raise ValueError("empty COBS body")
    output = bytearray()
    index = 0
    while index < len(data):
        code = data[index]
        index += 1
        if code == 0:
            raise ValueError("zero byte inside COBS body")
        count = code - 1
        if index + count > len(data):
            raise ValueError("COBS code exceeds input")
        output.extend(data[index:index + count])
        index += count
        if code != 0xFF and index < len(data):
            output.append(0)
        if len(output) > MAX_DECODED_SIZE:
            raise ValueError("decoded frame too large")
    return bytes(output)


def encode_frame(frame: Frame) -> bytes:
    if frame.version != PROTOCOL_VERSION:
        raise ValueError("unsupported protocol version")
    if not 0 <= frame.source <= 255 or not 0 <= frame.destination <= 255:
        raise ValueError("address outside u8 range")
    if not 0 <= frame.sequence <= 65535:
        raise ValueError("sequence outside u16 range")
    if len(frame.payload) > MAX_PAYLOAD:
        raise ValueError("payload too large")
    header = struct.pack(
        "<BBBBHB", frame.version, frame.message_type, frame.source,
        frame.destination, frame.sequence, len(frame.payload)
    )
    body = header + frame.payload
    decoded = body + struct.pack("<H", crc16_ccitt_false(body))
    return cobs_encode(decoded) + b"\x00"


def decode_frame(wire: bytes) -> Frame:
    if not wire.endswith(b"\x00"):
        raise ValueError("missing frame delimiter")
    encoded = wire[:-1]
    if not encoded or len(encoded) > MAX_COBS_BODY_SIZE:
        raise ValueError("invalid encoded frame length")
    decoded = cobs_decode(encoded)
    if len(decoded) < 9:
        raise ValueError("truncated frame")
    version, message_type, source, destination, sequence, payload_length = struct.unpack(
        "<BBBBHB", decoded[:7]
    )
    if version != PROTOCOL_VERSION:
        raise ValueError("unsupported protocol version")
    if payload_length > MAX_PAYLOAD or len(decoded) != 7 + payload_length + 2:
        raise ValueError("payload length mismatch")
    expected_crc, = struct.unpack("<H", decoded[-2:])
    if crc16_ccitt_false(decoded[:-2]) != expected_crc:
        raise ValueError("CRC mismatch")
    return Frame(message_type, source, destination, sequence,
                 decoded[7:-2], version)


class VirtualFanNode:
    """Deterministic node-side state model. All outputs/readings are simulated."""

    def __init__(
        self,
        node_id: int,
        safe_duty_bp: tuple[int, ...],
        watchdog_timeout_ms: int = 1500,
        tach_channel_count: Optional[int] = None,
        temperature_channel_count: int = 0,
    ) -> None:
        if not 1 <= node_id <= 254:
            raise ValueError("node ID must be 1..254")
        if not safe_duty_bp or any(not 0 <= value <= 10000 for value in safe_duty_bp):
            raise ValueError("provide a valid fallback duty for every zone")
        if watchdog_timeout_ms <= 0:
            raise ValueError("watchdog timeout must be positive")
        self.node_id = node_id
        self.safe_duty_bp = tuple(safe_duty_bp)
        self.applied_duty_bp = list(safe_duty_bp)
        self.watchdog_timeout_ms = watchdog_timeout_ms
        self.tach_channel_count = (
            len(safe_duty_bp) if tach_channel_count is None else tach_channel_count
        )
        self.temperature_channel_count = temperature_channel_count
        self.capability_flags = 0
        self.rpm = [0 for _ in range(self.tach_channel_count)]
        self.watchdog_fault = True
        self.last_heartbeat_ms: Optional[int] = None
        self._last_time_ms = 0

    @property
    def zone_count(self) -> int:
        return len(self.applied_duty_bp)

    def set_measured_rpm(self, channel: int, rpm: int) -> None:
        if not 0 <= channel < len(self.rpm) or not 0 <= rpm <= 0xFFFFFFFF:
            raise ValueError("invalid simulated tachometer reading")
        self.rpm[channel] = rpm

    def tick(self, now_ms: int) -> None:
        if now_ms < self._last_time_ms:
            raise ValueError("virtual time must be monotonic")
        self._last_time_ms = now_ms
        expired = (
            self.last_heartbeat_ms is None
            or now_ms - self.last_heartbeat_ms > self.watchdog_timeout_ms
        )
        if expired and not self.watchdog_fault:
            self.watchdog_fault = True
            self.applied_duty_bp[:] = self.safe_duty_bp

    def _reply(self, request: Frame, message_type: int, payload: bytes = b"") -> Frame:
        return Frame(message_type, self.node_id, MASTER_ADDRESS,
                     request.sequence, payload)

    def handle(self, request: Frame, now_ms: int) -> Optional[Frame]:
        self.tick(now_ms)
        if request.version != PROTOCOL_VERSION:
            return None
        if request.source != MASTER_ADDRESS or request.destination != self.node_id:
            return None

        if request.message_type == PING and not request.payload:
            payload = struct.pack(
                "<BBBHH", self.zone_count, self.tach_channel_count,
                self.temperature_channel_count, self.capability_flags,
                self.watchdog_timeout_ms
            )
            return self._reply(request, PONG, payload)

        if request.message_type == HEARTBEAT and not request.payload:
            self.last_heartbeat_ms = now_ms
            self.watchdog_fault = False
            return self._reply(request, HEARTBEAT_ACK)

        if request.message_type == SET_PWM:
            if len(request.payload) != 3:
                return self._reply(request, ERROR, bytes((2, SET_PWM)))
            zone, duty = struct.unpack("<BH", request.payload)
            if zone >= self.zone_count:
                return self._reply(request, ERROR, bytes((3, SET_PWM)))
            if duty > 10000:
                return self._reply(request, ERROR, bytes((4, SET_PWM)))
            self.applied_duty_bp[zone] = duty
            result = 0
            return self._reply(
                request, SET_PWM_ACK, struct.pack("<BHB", zone, duty, result)
            )

        if request.message_type == GET_STATUS:
            if len(request.payload) != 1:
                return self._reply(request, ERROR, bytes((2, GET_STATUS)))
            zone = request.payload[0]
            if zone >= self.zone_count:
                return self._reply(request, ERROR, bytes((3, GET_STATUS)))
            rpm = self.rpm[zone] if zone < len(self.rpm) else 0
            flags = WATCHDOG_FALLBACK if self.watchdog_fault else 0
            payload = struct.pack(
                "<BHIH", zone, self.applied_duty_bp[zone], rpm, flags
            )
            return self._reply(request, STATUS, payload)

        return self._reply(request, ERROR, bytes((1, request.message_type)))


def corrupt_wire_frame(wire: bytes) -> bytes:
    """Return a deterministically corrupted frame for negative integration tests."""
    if len(wire) < 4 or not wire.endswith(b"\x00"):
        raise ValueError("not a complete wire frame")
    changed = bytearray(wire)
    changed[-2] ^= 0x5A
    return bytes(changed)
