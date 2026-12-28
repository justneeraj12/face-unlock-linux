#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "$script_dir/.." && pwd)"
installed_root="/usr/share/face-unlock-linux"
dry_run=false
camera_args=()

usage() {
  echo "Usage:"
  echo "  face-unlock-setup"
  echo "  face-unlock-setup --dry-run"
  echo "  face-unlock-setup --camera INDEX"
  echo
  echo "Sets up the CPU models, per-user daemon, guided enrollment, and a"
  echo "guarded Hyprlock opt-in. PAM is never changed without a final explicit"
  echo "confirmation, a visible diff, and a rollback path."
}

while (( $# )); do
  case "$1" in
    --dry-run) dry_run=true; shift ;;
    --camera)
      [[ "${2:-}" =~ ^[0-9]{1,3}$ ]] || { usage; exit 1; }
      camera_args=(--camera "$2"); shift 2 ;;
    --help|-h) usage; exit 0 ;;
    *) usage; exit 1 ;;
  esac
done

find_executable() {
  local source_candidate="$1"
  local command_name="$2"
  if [[ -x "$source_candidate" ]]; then
    printf '%s\n' "$source_candidate"
    return 0
  fi
  # An older source install in ~/.local/bin may shadow the upgraded package.
  if [[ -x "/usr/bin/$command_name" ]]; then
    printf '/usr/bin/%s\n' "$command_name"
    return 0
  fi
  command -v "$command_name" 2>/dev/null || true
}

find_asset() {
  local source_candidate="$1"
  local installed_candidate="$2"
  if [[ -f "$source_candidate" ]]; then
    printf '%s\n' "$source_candidate"
  elif [[ -f "$installed_candidate" ]]; then
    printf '%s\n' "$installed_candidate"
  fi
}

daemon_source="$(find_executable "$repo_root/build/daemon/face-unlockd" face-unlockd)"
gui_binary="$(find_executable "$repo_root/build-gui/gui/face-unlock-enroll" face-unlock-enroll)"
model_downloader="$(find_asset "$script_dir/download-cpu-models.sh" "$installed_root/scripts/download-cpu-models.sh")"
service_source="$(find_asset "$repo_root/packaging/systemd/face-unlockd.service" "$installed_root/systemd/face-unlockd.service")"
hyprlock_installer="$(find_asset "$script_dir/apply-hyprlock-pam-install.sh" "$installed_root/scripts/apply-hyprlock-pam-install.sh")"
socket_client="$(find_asset "$script_dir/test-socket-client.sh" "$installed_root/scripts/test-socket-client.sh")"
config_writer="$(find_asset "$script_dir/setup-config.py" "$installed_root/scripts/setup-config.py")"

config_dir="$HOME/.config/face-unlock"
config_path="$config_dir/config.json"
data_dir="$HOME/.local/share/face-unlock"
model_dir="$data_dir/models"
daemon_target="$HOME/.local/bin/face-unlockd"
service_target="$HOME/.config/systemd/user/face-unlockd.service"
yunet_model="$model_dir/face_detection_yunet.onnx"
sface_model="$model_dir/face_recognition_sface_2021dec.onnx"
template_path="$data_dir/template.enc"
key_path="$data_dir/template.key"
manifest_path="$data_dir/enrollment.json"

echo "[face-unlock-setup] CPU face unlock setup"
echo "Daemon source: ${daemon_source:-missing}"
echo "Enrollment GUI: ${gui_binary:-missing}"
echo "Models: $model_dir"
echo "Config: $config_path"
echo "User service: $service_target"
echo
echo "Safety boundary:"
echo "  - password fallback remains available"
echo "  - authentication starts disabled"
echo "  - a live local match is required before Hyprlock opt-in"
echo "  - PAM changes require a visible diff and typed confirmation"
echo "  - Hyprlock autostart depends on the installed version and auth settings"
echo

missing=false
for command_name in curl sha256sum python3 systemctl; do
  if ! command -v "$command_name" >/dev/null 2>&1; then
    echo "ERROR: required command missing: $command_name"
    missing=true
  fi
done
for entry in \
  "daemon:$daemon_source" \
  "GUI:$gui_binary" \
  "model downloader:$model_downloader" \
  "service template:$service_source" \
  "Hyprlock installer:$hyprlock_installer" \
  "socket client:$socket_client" \
  "config writer:$config_writer"; do
  label="${entry%%:*}"
  path="${entry#*:}"
  if [[ -z "$path" ]]; then
    echo "ERROR: $label not found"
    missing=true
  fi
done
if [[ "$missing" == true ]]; then
  echo "Install the release package, or build the daemon and GUI first."
  exit 1
fi

if [[ "$dry_run" == true ]]; then
  echo "DRY RUN ONLY. No files, services, models, or PAM settings were changed."
  exit 0
fi

if (( EUID == 0 )); then
  echo "ERROR: run setup as your desktop user, without sudo."
  exit 1
fi

if [[ -z "${WAYLAND_DISPLAY:-}" && -z "${DISPLAY:-}" ]]; then
  echo "ERROR: run setup from the logged-in graphical desktop so enrollment can open."
  exit 1
fi

echo "This will create user files and start face-unlockd."
echo "It will not change PAM until after enrollment and a successful live match."
read -r -p "Type SETUP_FACE_UNLOCK to continue: " setup_answer
if [[ "$setup_answer" != "SETUP_FACE_UNLOCK" ]]; then
  echo "Aborted."
  exit 1
fi

mkdir -p "$config_dir" "$data_dir" "$model_dir" \
  "$HOME/.local/bin" "$HOME/.config/systemd/user"

opencv_version="$("$daemon_source" --opencv-version)"
FACE_UNLOCK_OPENCV_VERSION="$opencv_version" MODEL_DIR="$model_dir" "$model_downloader"
if [[ "$(readlink -f "$daemon_source")" != "$(readlink -m "$daemon_target")" ]]; then
  if [[ "$daemon_source" == /usr/bin/face-unlockd ]]; then
    ln -sfn "$daemon_source" "$daemon_target"
  else
    daemon_staging="$(mktemp "$HOME/.local/bin/.face-unlockd.XXXXXX")"
    install -m 0755 "$daemon_source" "$daemon_staging"
    mv -f "$daemon_staging" "$daemon_target"
  fi
fi
install -m 0644 "$service_source" "$service_target"

write_config() {
  local enabled="$1"
  shift
  python3 "$config_writer" "$config_path" "$yunet_model" "$sface_model" \
    "$enabled" "${camera_args[@]}" "$@"
}

write_config false --backup
validation_pending=false
rollback_validation() {
  if [[ "$validation_pending" == true ]]; then
    echo "Live validation did not finish; disabling authentication."
    if write_config false; then
      systemctl --user restart face-unlockd.service || true
    else
      systemctl --user disable --now face-unlockd.service || true
      echo "ERROR: configuration could not be disabled; the user service was stopped."
      echo "Repair $config_path before starting face-unlockd again."
    fi
  fi
}
trap rollback_validation EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

systemctl --user daemon-reload
systemctl --user enable face-unlockd.service
systemctl --user restart face-unlockd.service

socket_path="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/face-unlock.sock"
wait_for_daemon() {
  for _ in $(seq 1 50); do
    if [[ -S "$socket_path" ]] && FACE_UNLOCK_SOCKET_PATH="$socket_path" \
      FACE_UNLOCK_CLIENT_TIMEOUT_SECONDS=0.2 "$socket_client" ping >/dev/null 2>&1; then
      return 0
    fi
    sleep 0.1
  done
  echo "ERROR: daemon is unavailable; inspect journalctl --user -u face-unlockd.service"
  return 1
}
wait_for_daemon

echo
echo "Opening guided enrollment. Complete all five poses and commit the profile."
"$gui_binary"

if [[ ! -s "$template_path" || ! -s "$key_path" || ! -s "$manifest_path" ]]; then
  echo "ERROR: enrollment was not committed. Authentication remains disabled."
  echo "Expected template, key, and enrollment manifest under: $data_dir"
  echo "Re-run face-unlock-setup when ready."
  exit 1
fi

validation_pending=true
write_config true
systemctl --user restart face-unlockd.service
wait_for_daemon

echo
read -r -p "Look directly at the camera, then press Enter for the live validation. " _
auth_output="$(FACE_UNLOCK_SOCKET_PATH="$socket_path" "$socket_client" auth 2>&1 || true)"
echo "$auth_output"
if ! python3 -c 'import json,sys; r=json.load(sys.stdin); sys.exit(0 if r.get("status")=="ok" and r.get("op")=="auth" and r.get("reason")=="matched" and r.get("camera_released") is True else 1)' <<<"$auth_output"; then
  echo "ERROR: live validation failed."
  echo "PAM was not changed. Check camera lighting, enrollment, and service logs."
  exit 1
fi
validation_pending=false

echo
echo "Live CPU authentication passed and the camera was released."
echo "Hyprlock 0.9.8+ can start PAM automatically when native fingerprint auth is off."
echo "Use a current Hyprlock release for its session-lock startup fixes."
echo "The next step prints an exact diff, backup path, and rollback command."
read -r -p "Type REVIEW_HYPRLOCK_PAM to continue, or press Enter to stop safely: " pam_answer
if [[ "$pam_answer" != "REVIEW_HYPRLOCK_PAM" ]]; then
  echo "Setup complete without PAM changes."
  echo "Run this review later: $hyprlock_installer"
  exit 0
fi

"$hyprlock_installer"
echo
read -r -p "After reviewing the dry-run, type APPLY_REVIEWED_HYPRLOCK to enter guarded apply: " apply_answer
if [[ "$apply_answer" != "APPLY_REVIEWED_HYPRLOCK" ]]; then
  echo "Setup complete without PAM changes."
  exit 0
fi

"$hyprlock_installer" --apply
