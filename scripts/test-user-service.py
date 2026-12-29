#!/usr/bin/env python3
"""Exercise user-unit sandbox settings with /usr/bin/true, never the camera."""
import configparser
import os
from pathlib import Path
import shutil
import subprocess
import sys


def main():
    if not shutil.which("systemd-run") or not shutil.which("systemctl"):
        print("user_service_sandbox: skipped_no_systemd")
        return 77
    bus = subprocess.run(["systemctl", "--user", "show-environment"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5)
    if bus.returncode:
        print("user_service_sandbox: skipped_no_user_manager")
        return 77
    service = configparser.ConfigParser(interpolation=None, strict=False)
    service.optionxform = str
    service.read(sys.argv[1])
    settings = service["Service"]
    # Exercise every sandbox setting in the shipped unit, without starting its
    # daemon, inheriting restart behavior, or modifying any persistent unit.
    sandbox_keys = ("NoNewPrivileges", "PrivateTmp", "ProtectSystem", "ProtectControlGroups",
                    "ProtectKernelModules", "ProtectKernelTunables", "RestrictSUIDSGID",
                    "ReadWritePaths", "UMask", "LimitCORE")
    command = ["systemd-run", "--user", "--quiet", "--wait", "--pipe", "--collect"]
    for key in sandbox_keys:
        if key in settings:
            value = settings[key].replace("%h", str(Path.home())).replace(
                "%t", os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}"))
            command.append(f"--property={key}={value}")
    result = subprocess.run(command + ["/usr/bin/true"], timeout=15)
    print(f"user_service_sandbox: {'ok' if result.returncode == 0 else 'failed'}")
    return result.returncode


if __name__ == "__main__":
    sys.exit(main())
