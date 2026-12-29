#!/usr/bin/env python3
"""Exercise configuration upgrades without touching the user's home or services."""
import importlib.util
import json
from pathlib import Path
import stat
import os
import shutil
import socket
import subprocess
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("setup_config", Path(__file__).with_name("setup-config.py"))
config = importlib.util.module_from_spec(spec)
spec.loader.exec_module(config)


class SetupConfigTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="face-unlock-setup-test-")
        self.addCleanup(self.directory.cleanup)
        self.path = Path(self.directory.name) / "config.json"

    def update(self, **kwargs):
        config.update_config(self.path, "/models/yunet", "/models/sface", **kwargs)

    def test_upgrade_preserves_camera_and_stricter_threshold(self):
        original = '{"camera_index":2,"authentication_threshold":0.65,"custom_setting":17}'
        self.path.write_text(original)
        self.update(enabled=False, backup=True)
        value = json.loads(self.path.read_text())
        self.assertEqual(value["camera_index"], 2)
        self.assertEqual(value["authentication_threshold"], 0.65)
        self.assertEqual(value["custom_setting"], 17)
        self.assertFalse(value["authentication_enabled"])
        self.assertEqual(stat.S_IMODE(self.path.stat().st_mode), 0o600)
        backup, = self.path.parent.glob("config.json.backup.*")
        self.assertEqual(backup.read_text(), original)
        self.update(enabled=True, camera=3)
        self.assertEqual(json.loads(self.path.read_text())["camera_index"], 3)
        self.update(enabled=False)
        self.assertFalse(json.loads(self.path.read_text())["authentication_enabled"])

    def test_refuses_symlink_and_malformed_settings(self):
        target = self.path.with_name("unrelated")
        target.write_text("keep me")
        self.path.symlink_to(target)
        with self.assertRaises(OSError):
            self.update(enabled=False)
        self.assertEqual(target.read_text(), "keep me")
        self.path.unlink()
        for original in ('{bad', '[]', '{"camera_index":true}',
                         '{"authentication_threshold":0.2}', '{"camera_index":-1}'):
            self.path.write_text(original)
            with self.assertRaises(ValueError):
                self.update(enabled=False)
            self.assertEqual(self.path.read_text(), original)

    def test_first_install_is_disabled(self):
        self.update(enabled=False)
        value = json.loads(self.path.read_text())
        self.assertFalse(value["authentication_enabled"])
        self.assertEqual(value["authentication_required_matches"], 2)
        self.assertEqual(value["max_auth_attempts"], 3)


@unittest.skipIf(os.getuid() == 0, "setup intentionally refuses root")
class SetupFlowTests(unittest.TestCase):
    def test_security_hold_never_authenticates_or_offers_pam(self):
        scripts = Path(__file__).resolve().parent
        with tempfile.TemporaryDirectory(prefix="face-unlock-flow-") as directory:
            root = Path(directory)
            (root / "scripts").mkdir()
            (root / "packaging/systemd").mkdir(parents=True)
            (root / "home").mkdir()
            for name in ("face-unlock-setup.sh", "setup-config.py"):
                shutil.copy2(scripts / name, root / "scripts" / name)
            (root / "packaging/systemd/face-unlockd.service").write_text("[Service]\n")

            def executable(relative, body):
                path = root / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("#!/usr/bin/env bash\nset -eu\n" + body)
                path.chmod(0o755)

            executable("build/daemon/face-unlockd", "echo 4.10.0\n")
            executable("build-gui/gui/face-unlock-enroll",
                       'for name in template.enc template.key enrollment.json; do\n'
                       '  printf fixture > "$HOME/.local/share/face-unlock/$name"\ndone\n')
            executable("scripts/download-cpu-models.sh", "exit 0\n")
            executable("scripts/apply-hyprlock-pam-install.sh", "exit 99\n")
            executable("scripts/test-socket-client.sh",
                       'if [[ "$1" == ping ]]; then\n'
                       '  printf \'{"status":"ok","op":"ping"}\\n\'\n'
                       'else\n  exit 98\nfi\n')
            executable("bin/systemctl", 'printf "%s\\n" "$*" >> "$HOME/service-calls"\n')
            runtime = root / "run"
            runtime.mkdir()
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as endpoint:
                endpoint.bind(str(runtime / "face-unlock.sock"))
                env = dict(os.environ, HOME=str(root / "home"), XDG_RUNTIME_DIR=str(runtime),
                           WAYLAND_DISPLAY="fixture", PATH=str(root / "bin") + os.pathsep + os.environ["PATH"])
                config = root / "home/.config/face-unlock/config.json"
                config.parent.mkdir(parents=True)
                for answer in ("SETUP_FACE_UNLOCK\n\n", "SETUP_FACE_UNLOCK\n"):
                    config.write_text('{"authentication_enabled":true,"presentation_model_path":"/fixture/model.onnx"}')
                    result = subprocess.run([str(root / "scripts/face-unlock-setup.sh"), "--camera", "2"],
                                            input=answer, text=True, capture_output=True, env=env, timeout=10)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertIn("Authentication remains disabled", result.stdout)
                    self.assertNotIn("Live CPU authentication passed", result.stdout)
                    payload = json.loads(config.read_text())
                    self.assertFalse(payload["authentication_enabled"], result.stdout + result.stderr)
                    self.assertEqual(payload["camera_index"], 2)
                calls = (root / "home/service-calls").read_text()
                self.assertIn("--user restart face-unlockd.service", calls)
                self.assertNotIn("--user enable --now", calls)


if __name__ == "__main__":
    unittest.main()
