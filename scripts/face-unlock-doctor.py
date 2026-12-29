#!/usr/bin/env python3
"""Read-only diagnostics. Does not open a camera, authenticate, or print biometrics."""
import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import socket
import subprocess
import time


def version(command):
    if not shutil.which(command[0]):
        return "not_installed"
    try:
        result = subprocess.run(command, capture_output=True, text=True, timeout=3)
        if result.returncode != 0:
            return "unavailable"
        return result.stdout.strip().splitlines()[0][:120] if result.stdout.strip() else "unavailable"
    except (OSError, subprocess.TimeoutExpired):
        return "unavailable"


def query(operation):
    runtime = os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}")
    request = json.dumps({"op": operation, "client": "doctor"}, separators=(",", ":")) + "\n"
    deadline = time.monotonic() + 1
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
            client.settimeout(1)
            client.connect(str(Path(runtime) / "face-unlock.sock"))
            client.sendall(request.encode())
            data = bytearray()
            while b"\n" not in data:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError()
                client.settimeout(remaining)
                chunk = client.recv(4096)
                if not chunk:
                    return {"status": "unavailable"}
                data.extend(chunk)
                if len(data) > 65536:
                    return {"status": "invalid_response"}
            result = json.loads(data.partition(b"\n")[0])
            if not isinstance(result, dict) or result.get("op") != operation:
                return {"status": "invalid_response"}
            return result
    except (OSError, ValueError):
        return {"status": "unavailable"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="print a report suitable for a hardware issue")
    args = parser.parse_args()
    cameras = []
    for device in sorted(Path("/sys/class/video4linux").glob("video*")):
        try:
            cameras.append({"device": device.name, "name": (device / "name").read_text().strip()[:100]})
        except OSError:
            pass
    template = query("template_status")
    policy = query("lockscreen_policy")
    report = {
        "format": "face-unlock-diagnostics-v1",
        "platform": platform.freedesktop_os_release().get("PRETTY_NAME", "unknown"),
        "architecture": platform.machine(),
        "kernel": platform.release(),
        "daemon_version": version(["face-unlockd", "--version"]),
        "opencv_version": version(["face-unlockd", "--opencv-version"]),
        "hyprlock_version": version(["hyprlock", "--version"]),
        "daemon_status": query("ping").get("status", "unavailable"),
        "profile": {key: template.get(key, "unknown") for key in ("template", "enrollment", "key", "template_decrypt")},
        "authentication_enabled": policy.get("authentication_enabled", False),
        "cameras": cameras,
        "camera_opened_by_diagnostics": False,
        "presentation_attack_protection": False,
        "presentation_check_status": policy.get("presentation_check_status", "not_implemented"),
        "maximum_scan_attempts": policy.get("maximum_scan_attempts", "legacy_policy"),
    }
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"Face Unlock {report['daemon_version']} · {report['platform']}")
        print(f"Daemon: {report['daemon_status']} | OpenCV: {report['opencv_version']}")
        print(f"Hyprlock: {report['hyprlock_version']}")
        print(f"Authentication enabled: {report['authentication_enabled']}")
        print(f"Presentation check: {report['presentation_check_status']} (spoof resistance not validated)")
        print("Profile: " + ", ".join(f"{key}={value}" for key, value in report["profile"].items()))
        for camera in cameras:
            print(f"Camera: /dev/{camera['device']} ({camera['name']})")
        if report["daemon_status"] != "ok":
            print("Next: run face-unlock-setup, or inspect journalctl --user -u face-unlockd.service")
        print("No camera was opened. Use --json for a shareable diagnostic report.")


if __name__ == "__main__":
    main()
