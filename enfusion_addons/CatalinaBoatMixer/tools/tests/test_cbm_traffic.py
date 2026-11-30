import importlib.util
import json
from pathlib import Path
import socket
import tempfile
import threading
import time
import unittest

spec = importlib.util.spec_from_file_location('traffic', Path(__file__).resolve().parents[1] / 'Measure-CBM_Traffic.py')
traffic = importlib.util.module_from_spec(spec)
spec.loader.exec_module(traffic)


class TrafficTests(unittest.TestCase):
    def test_two_clients_keep_separate_connections_and_exact_byte_counts(self):
        with tempfile.TemporaryDirectory() as temp, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
            directory = Path(temp)
            server.bind(('127.0.0.1', 0))
            server.settimeout(3)
            errors = []

            def run():
                try:
                    traffic.relay(directory, server.getsockname()[1], 2)
                except Exception as error:
                    errors.append(error)

            thread = threading.Thread(target=run, daemon=True)
            thread.start()
            try:
                deadline = time.monotonic() + 3
                while not (directory / 'traffic-ready.json').exists() and time.monotonic() < deadline:
                    time.sleep(0.01)
                ports = json.loads((directory / 'traffic-ready.json').read_text())
                (directory / 'traffic.measure').touch()
                time.sleep(0.1)
                peers = []
                for number, port in enumerate(ports, 1):
                    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
                        client.settimeout(3)
                        payload = bytes([number]) * (number * 10)
                        client.sendto(payload, ('127.0.0.1', port))
                        received, peer = server.recvfrom(65535)
                        peers.append(peer)
                        self.assertEqual(received, payload)
                        server.sendto(payload * 2, peer)
                        self.assertEqual(client.recv(65535), payload * 2)
                self.assertNotEqual(*peers)
            finally:
                (directory / 'traffic.stop').touch()
                thread.join(3)
            self.assertFalse(thread.is_alive())
            self.assertEqual(errors, [])
            result = json.loads((directory / 'traffic-summary.json').read_text())
            for number in (1, 2):
                counts = result['clients'][str(number)]
                self.assertEqual(counts['upload_bytes'], number * 10)
                self.assertEqual(counts['download_bytes'], number * 20)
                self.assertEqual(counts['upload_packets'], 1)
                self.assertEqual(counts['download_packets'], 1)


if __name__ == '__main__':
    unittest.main()
