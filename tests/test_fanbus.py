import struct
import unittest

from sim.fanbus import (
    BROADCAST_ADDRESS, ERROR, GET_STATUS, HEARTBEAT, HEARTBEAT_ACK,
    PING, PONG, SET_PWM, SET_PWM_ACK, STATUS, WATCHDOG_FALLBACK,
    Frame, VirtualFanNode, crc16_ccitt_false, decode_frame, encode_frame,
)


class CodecTests(unittest.TestCase):
    def test_crc_known_vector(self):
        self.assertEqual(crc16_ccitt_false(b"123456789"), 0x29B1)

    def test_round_trip_with_zero_bytes(self):
        frame = Frame(SET_PWM, 0, 7, 0x1234, bytes((0, 0x10, 0x27)))
        wire = encode_frame(frame)
        self.assertEqual(wire[-1], 0)
        self.assertNotIn(0, wire[:-1])
        self.assertEqual(decode_frame(wire), frame)

    def test_maximum_payload_round_trip(self):
        payload = bytes(i % 4 for i in range(32))
        frame = Frame(0x55, 0, 254, 65535, payload)
        self.assertEqual(decode_frame(encode_frame(frame)), frame)

    def test_corrupt_frame_rejected(self):
        wire = bytearray(encode_frame(Frame(PING, 0, 1, 1)))
        wire[-2] ^= 0x40
        with self.assertRaises(ValueError):
            decode_frame(bytes(wire))

    def test_missing_delimiter_rejected(self):
        with self.assertRaises(ValueError):
            decode_frame(encode_frame(Frame(PING, 0, 1, 1))[:-1])

    def test_oversized_payload_rejected(self):
        with self.assertRaises(ValueError):
            encode_frame(Frame(PING, 0, 1, 1, bytes(33)))


class VirtualNodeTests(unittest.TestCase):
    def setUp(self):
        self.node = VirtualFanNode(
            node_id=1, safe_duty_bp=(10000, 8500),
            watchdog_timeout_ms=1500
        )

    def request(self, message_type, payload=b"", sequence=1, destination=1):
        return Frame(message_type, 0, destination, sequence, payload)

    def test_ping_returns_capabilities_without_clearing_watchdog(self):
        response = self.node.handle(self.request(PING), 0)
        self.assertEqual(response.message_type, PONG)
        zones, tach, temperature, flags, watchdog = struct.unpack(
            "<BBBHH", response.payload
        )
        self.assertEqual((zones, tach, temperature, flags, watchdog),
                         (2, 2, 0, 0, 1500))
        self.assertTrue(self.node.watchdog_fault)

    def test_heartbeat_clears_watchdog(self):
        response = self.node.handle(self.request(HEARTBEAT), 100)
        self.assertEqual(response.message_type, HEARTBEAT_ACK)
        self.assertFalse(self.node.watchdog_fault)

    def test_set_pwm_ack_reports_applied_value(self):
        response = self.node.handle(
            self.request(SET_PWM, struct.pack("<BH", 1, 6250)), 100
        )
        self.assertEqual(response.message_type, SET_PWM_ACK)
        self.assertEqual(struct.unpack("<BHB", response.payload), (1, 6250, 0))
        self.assertEqual(self.node.applied_duty_bp[1], 6250)

    def test_invalid_setpoint_returns_error_without_mutation(self):
        response = self.node.handle(
            self.request(SET_PWM, struct.pack("<BH", 4, 5000)), 100
        )
        self.assertEqual(response.message_type, ERROR)
        self.assertEqual(self.node.applied_duty_bp, [10000, 8500])

    def test_status_separates_applied_duty_from_measured_rpm(self):
        self.node.handle(self.request(HEARTBEAT), 10)
        self.node.set_measured_rpm(0, 4123)
        response = self.node.handle(self.request(GET_STATUS, b"\x00"), 50)
        zone, duty, rpm, flags = struct.unpack("<BHIH", response.payload)
        self.assertEqual((zone, duty, rpm, flags), (0, 10000, 4123, 0))

    def test_watchdog_restores_local_fallback_profile(self):
        self.node.handle(self.request(HEARTBEAT), 100)
        self.node.handle(
            self.request(SET_PWM, struct.pack("<BH", 0, 2500)), 200
        )
        self.node.tick(1701)
        self.assertTrue(self.node.watchdog_fault)
        self.assertEqual(self.node.applied_duty_bp, [10000, 8500])
        response = self.node.handle(self.request(GET_STATUS, b"\x00"), 1702)
        self.assertEqual(
            struct.unpack("<BHIH", response.payload)[3],
            WATCHDOG_FALLBACK
        )

    def test_unaddressed_and_non_master_frames_are_ignored(self):
        wrong_address = self.request(PING, destination=BROADCAST_ADDRESS)
        self.assertIsNone(self.node.handle(wrong_address, 0))
        wrong_source = Frame(PING, 2, 1, 1)
        self.assertIsNone(self.node.handle(wrong_source, 0))

    def test_non_monotonic_virtual_time_rejected(self):
        self.node.tick(100)
        with self.assertRaises(ValueError):
            self.node.tick(99)


if __name__ == "__main__":
    unittest.main()
