#!/usr/bin/env python3
"""Camera-free tests for the optional Hyprlock status reader."""
import json
import os
from pathlib import Path
import tempfile
import socket
import subprocess
import sys
import time
import unittest

TOOL = str(Path(sys.argv.pop(1)).resolve())
DAEMON = str(Path(sys.argv.pop(1)).resolve())
FALLBACK = "Enter password to unlock"


class LockStatusTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="face-unlock-status-test-")
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        self.path = self.directory / "face-unlock-scan-status"
        self.expiry = time.clock_gettime_ns(time.CLOCK_BOOTTIME) // 1_000_000 + 10000

    def write(self, data):
        self.path.write_text(data)
        self.path.chmod(0o600)

    def read(self):
        return subprocess.check_output([TOOL], env={**os.environ, "XDG_RUNTIME_DIR": str(self.directory)},
                                       text=True, timeout=2).strip()

    def test_states(self):
        for state, expected in (("scanning", "Scanning for a face…"),
                                ("scanning_1", "Scanning for a face… 1/3"),
                                ("scanning_2", "Scanning for a face… 2/3"),
                                ("scanning_3", "Scanning for a face… 3/3"),
                                ("low_light", "More light needed · Password available"),
                                ("overexposed", "Reduce glare · Password available"),
                                ("recognized", "Face recognized"),
                                ("failed", "Failed · Enter password to unlock"),
                                ("password", FALLBACK)):
            self.write(f"1 {state} {self.expiry}\n")
            self.assertEqual(self.read(), expected)

    def test_invalid_and_expired(self):
        self.assertEqual(self.read(), FALLBACK)
        for data in ("", "1 scanning 0", "1 recognized -1", "1 scanning 9223372036854775807",
                     f"2 scanning {self.expiry}", "1 scanning never", f"1 unknown {self.expiry}",
                     f"1 scanning {self.expiry} extra", "x" * 129):
            self.write(data)
            self.assertEqual(self.read(), FALLBACK, data)

    def test_permissions_links_and_fifo(self):
        self.write(f"1 scanning {self.expiry}")
        self.path.chmod(0o644)
        self.assertEqual(self.read(), FALLBACK)
        self.path.unlink()
        self.path.symlink_to("missing")
        self.assertEqual(self.read(), FALLBACK)
        self.path.unlink()
        os.mkfifo(self.path, 0o600)
        self.assertEqual(self.read(), FALLBACK)
        self.path.unlink()
        self.write(f"1 scanning {self.expiry}")
        self.directory.chmod(0o755)
        self.assertEqual(self.read(), FALLBACK)
        self.directory.chmod(0o700)

    def test_disabled_daemon_publishes_password_without_camera(self):
        with tempfile.TemporaryDirectory(prefix="face-unlock-status-home-") as data:
            environment = {**os.environ, "HOME": data, "XDG_RUNTIME_DIR": str(self.directory)}
            environment.pop("FACE_UNLOCK_DEV_ALLOW", None)
            process = subprocess.Popen([DAEMON, "--detector", "noop", "--serve"], env=environment,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                path = self.directory / "face-unlock.sock"
                deadline = time.monotonic() + 5
                while not path.is_socket() and time.monotonic() < deadline:
                    time.sleep(0.02)
                with socket.socket(socket.AF_UNIX) as client:
                    client.settimeout(2)
                    client.connect(str(path))
                    client.sendall(b'{"op":"auth","client":"status_test"}\n')
                    received = b""
                    while b"\n" not in received:
                        part = client.recv(65536)
                        self.assertTrue(part)
                        received += part
                self.assertEqual(json.loads(received)["reason"], "authentication_disabled")
                self.assertTrue(self.path.is_file())
                self.assertEqual(self.read(), FALLBACK)
            finally:
                process.terminate()
                process.wait(timeout=3)


if __name__ == "__main__":
    unittest.main()
