#!/usr/bin/env python3
"""Exercise real IPC caller-lifetime reservations without opening a camera."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time


def main():
    daemon = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="face-unlock-session-test-") as temporary:
        root = Path(temporary)
        config = root / ".config/face-unlock/config.json"
        config.parent.mkdir(parents=True)
        config.write_text(json.dumps({"authentication_enabled": True}))
        runtime = root / "runtime"
        runtime.mkdir(mode=0o700)
        env = {**os.environ, "HOME": str(root), "XDG_RUNTIME_DIR": str(runtime),
               "FACE_UNLOCK_DEV_ALLOW": "0", "FACE_UNLOCK_ALLOW_ROOT_AUTH": "0"}

        def query(operation="auth"):
            with socket.socket(socket.AF_UNIX) as client:
                client.settimeout(2)
                client.connect(str(runtime / "face-unlock.sock"))
                client.sendall(json.dumps({"op": operation}).encode() + b"\n")
                data = b""
                while b"\n" not in data:
                    part = client.recv(4096)
                    assert part
                    data += part
                return json.loads(data)

        def start():
            process = subprocess.Popen([daemon, "--daemon"], env=env,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            for _ in range(200):
                if (runtime / "face-unlock.sock").is_socket():
                    return process
                if process.poll() is not None:
                    raise RuntimeError("test daemon failed to start")
                time.sleep(.01)
            process.terminate()
            process.wait(timeout=3)
            raise RuntimeError("test socket unavailable")

        process = start()
        try:
            policy = query("lockscreen_policy")
            assert policy["maximum_scan_attempts"] == 3
            assert policy["failed_attempt_cooldown_ms"] == 0
            assert policy["presentation_check_required"] is True
            first = query()
            assert first["reason"] == "template_missing", first
            assert first["password_required"] is True and first["auth_attempts_remaining"] == 0
            assert query()["reason"] == "password_required", "fresh IPC/PAM transaction reset the guard"
            query("lockscreen_password_started")
            assert query()["reason"] == "password_required", "password-started IPC reset the guard"
            assert query("camera_status")["camera_open"] is False
        finally:
            process.terminate()
            process.wait(timeout=3)
        process = start()
        try:
            assert query()["reason"] == "password_required", "daemon restart reset the guard"
            markers = list(runtime.glob("face-unlock-auth-session-*"))
            assert len(markers) == 1 and markers[0].stat().st_mode & 0o777 == 0o600
            # A genuinely new caller process gets its own one-shot batch; it is
            # not allowed to clear the still-running parent caller's reservation.
            child = subprocess.check_output([sys.executable, "-c", """
import json, os, socket
with socket.socket(socket.AF_UNIX) as s:
    s.connect(os.environ['XDG_RUNTIME_DIR'] + '/face-unlock.sock')
    s.sendall(b'{"op":"auth"}\\n')
    print(json.loads(s.recv(4096))['reason'])
"""], env=env, text=True, timeout=3).strip()
            assert child == "template_missing", child
            assert query()["reason"] == "password_required"
            assert len(list(runtime.glob("face-unlock-auth-session-*"))) == 1, "dead caller marker not cleaned"
        finally:
            process.terminate()
            process.wait(timeout=3)
        print("auth_session_guard: ok (PAM retries, daemon restart, untrusted reset, new caller)")


if __name__ == "__main__":
    main()
