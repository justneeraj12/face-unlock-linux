#!/usr/bin/env bash
set -euo pipefail

echo "[check-scripts] Checking required scripts"

required_scripts=(
  install.sh
  scripts/setup-config.py
  scripts/test-setup.py
  scripts/test-lock-status.py
  scripts/test-auth-session-guard.py
  scripts/test-presentation-evaluator.py
  scripts/download-presentation-model.sh
  scripts/face-unlock-doctor.py
  scripts/check-docs.sh
  scripts/check-json.sh
  scripts/ci-install-deps.sh
  scripts/build.sh
  scripts/build-gui.sh
  scripts/test.sh
  scripts/verify-local.sh
  scripts/audit-dependencies.sh
  scripts/pam-module-path.sh
  scripts/package-deb.sh
  scripts/face-unlock-setup.sh
  scripts/test-socket-client.sh
  scripts/install-fake-pam-test.sh
  scripts/remove-fake-pam-test.sh
  scripts/install-user-service.sh
  scripts/remove-user-service.sh
  scripts/plan-sudo-pam-install.sh
  scripts/apply-sudo-pam-install.sh
  scripts/rollback-sudo-pam.sh
  scripts/plan-hyprlock-pam-install.sh
  scripts/apply-hyprlock-pam-install.sh
  scripts/rollback-hyprlock-pam.sh
  scripts/test-hyprlock-dry-run.sh
  scripts/test-sudo-dry-run.sh
  scripts/test-key-template-flow.sh
  scripts/test-daemon-metadata.sh
  scripts/test-auth-reasons.sh
  scripts/test-camera-lease-protocol.sh
  scripts/test-enrollment-protocol.sh
  scripts/benchmark-camera-lease.sh
  scripts/benchmark-native-verification.sh
  scripts/test-python-detectors.sh
  scripts/test-detector-output-generation.sh
  scripts/test-detector-backends.sh
  scripts/test-cpu-face-profile.sh
  scripts/test-cpu-recognizer.sh
  scripts/download-cpu-models.sh
  scripts/test-model-selection.sh
  scripts/validate-enrollment-manifest.py
  scripts/validate-model-eval-metrics.py
  scripts/validate-detector-output.py
)

missing=0

for script in "${required_scripts[@]}"; do
  if [[ ! -f "$script" ]]; then
    echo "[MISSING] $script"
    missing=1
    continue
  fi

  if [[ ! -x "$script" ]]; then
    echo "[NOT EXECUTABLE] $script"
    missing=1
    continue
  fi

  echo "[OK] $script"
done

if [[ "$missing" -ne 0 ]]; then
  echo "[check-scripts] FAILED"
  exit 1
fi

echo "[check-scripts] OK"
