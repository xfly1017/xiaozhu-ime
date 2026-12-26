import socket
import struct
import unittest

from clipboard_lan import encode, receive


class LanTests(unittest.TestCase):
    def exercise(self, packet, accepted):
        sender, receiver = socket.socketpair()
        try:
            sender.sendall(packet)
            return receive(receiver, b"k" * 32, lambda item: accepted.append(item) or True, now=1000)
        finally:
            sender.close()
            receiver.close()

    def test_authenticated_message_is_delivered(self):
        accepted = []
        self.exercise(encode({"blob": "ciphertext"}, b"k" * 32, now=1000), accepted)
        self.assertEqual(accepted, [{"blob": "ciphertext"}])

    def test_wrong_account_and_expired_message_are_rejected(self):
        for key, timestamp in ((b"x" * 32, 1000), (b"k" * 32, 800)):
            accepted = []
            with self.assertRaises(ValueError):
                self.exercise(encode({"blob": "ciphertext"}, key, now=timestamp), accepted)
            self.assertEqual(accepted, [])

    def test_oversized_frame_rejected_before_reading_body(self):
        with self.assertRaises(ValueError):
            self.exercise(struct.pack("!I", 1000000), [])


if __name__ == "__main__":
    unittest.main()
