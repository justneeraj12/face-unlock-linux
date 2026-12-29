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
  echo "Sets up CPU models, the per-user daemon, and guided enrollment."
  echo "Security hold: authentication stays disabled after reported photo acceptance."
  echo "This setup does not authenticate or offer PAM activation."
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
echo "  - authentication stays disabled after enrollment"
echo "  - beta.2 accepted a photograph; experimental defenses are not validated"
echo "  - a genuine-face match alone does not establish spoof resistance"
echo "  - no PAM changes or activation offer during this security hold"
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
echo "It will leave authentication disabled and will not change PAM."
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

echo "Enrollment complete. Authentication remains disabled; PAM was not changed."
echo "Security hold: evaluate the photo/replay defense before considering activation."
echo "Use the isolated no-unlock evaluator described in docs/presentation-attack-defense.md."
