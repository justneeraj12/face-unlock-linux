#!/usr/bin/env python3
"""Preserve user settings while atomically updating the bounded beta configuration."""

import argparse
import json
import os
from pathlib import Path
import stat
import tempfile


def update_config(path, detector_model, recognizer_model, enabled, camera=None, backup=False):
    path = Path(path)
    original = None
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    except FileNotFoundError:
        payload = {}
    else:
        with os.fdopen(fd, "rb") as source:
            info = os.fstat(source.fileno())
            if not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid() or info.st_size > 65536:
                raise ValueError("config must be a user-owned regular file of at most 64 KiB")
            original = source.read(65537)
        if len(original) > 65536:
            raise ValueError("config exceeds 64 KiB")
        payload = json.loads(original)
        if not isinstance(payload, dict):
            raise ValueError("config must be a JSON object")
    selected_camera = camera if camera is not None else payload.get("camera_index", 0)
    if type(selected_camera) is not int or not 0 <= selected_camera <= 255:
        raise ValueError("camera_index must be an integer from 0 to 255")
    threshold = payload.get("authentication_threshold", 0.50)
    if type(threshold) not in (int, float) or not 0.50 <= threshold <= 0.95:
        raise ValueError("beta authentication_threshold must be between 0.50 and 0.95")
    threads = payload.get("cpu_threads", 4)
    if type(threads) is not int or not 1 <= threads <= 8:
        raise ValueError("cpu_threads must be an integer from 1 to 8")
    payload.update({
        "camera_index": selected_camera,
        "cpu_threads": threads,
        "detector_backend": "yunet",
        "detector_model_path": detector_model,
        "recognizer_model_path": recognizer_model,
        "max_auth_attempts": 3,
        "authentication_enabled": enabled,
        "authentication_threshold": threshold,
        "authentication_timeout_ms": 2800,
        "authentication_required_matches": 2,
    })
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    if backup and original is not None:
        fd, saved = tempfile.mkstemp(prefix="config.json.backup.", dir=path.parent)
        with os.fdopen(fd, "wb") as target:
            target.write(original)
            target.flush()
            os.fsync(target.fileno())
        print(f"Config backup: {saved}")
    fd, temporary = tempfile.mkstemp(prefix=".config.", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as target:
            json.dump(payload, target, indent=2, allow_nan=False)
            target.write("\n")
            target.flush()
            os.fsync(target.fileno())
        os.replace(temporary, path)
        directory = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path")
    parser.add_argument("detector_model")
    parser.add_argument("recognizer_model")
    parser.add_argument("enabled", choices=("true", "false"))
    parser.add_argument("--camera", type=int)
    parser.add_argument("--backup", action="store_true")
    args = parser.parse_args()
    try:
        update_config(args.path, args.detector_model, args.recognizer_model,
                      args.enabled == "true", args.camera, args.backup)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Config update refused: {error}\n")


if __name__ == "__main__":
    main()
