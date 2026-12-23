import io
import unittest
from unittest.mock import Mock

from ai_debug import DATA, HEADER, WELCOME, receive, request


class DebugClientTest(unittest.TestCase):
    def test_request(self):
        sock = Mock()
        payload = b'guard\n\x1b[2J'
        stream = io.BytesIO(HEADER.pack(len(payload), DATA) + payload)
        command = 'update 7 1 Keep Keep ' + 'name' * 40
        self.assertEqual(request(sock, stream, command), 'guard\n?[2J')
        sock.sendall.assert_called_once_with(HEADER.pack(len(command), DATA) + command.encode())
        with self.assertRaises(ValueError):
            request(sock, stream, 'x' * 1025)

    def test_invalid_frames(self):
        for frame in (b'', HEADER.pack(3, DATA) + b'x'):
            with self.assertRaises(ConnectionError):
                receive(io.BytesIO(frame), DATA)
        for frame in (HEADER.pack(0, DATA), HEADER.pack(65537, DATA), HEADER.pack(4, WELCOME)):
            with self.assertRaises(ValueError):
                receive(io.BytesIO(frame), DATA)
        with self.assertRaises(ValueError):
            receive(io.BytesIO(HEADER.pack(1, WELCOME)), WELCOME)
