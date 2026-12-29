#!/usr/bin/env bash
set -euo pipefail

# Optional evaluation artifact, never part of normal installation or enrollment.
model_dir=${MODEL_DIR:-models/experimental}
target="$model_dir/anti-spoof-mn3.onnx"
checksum=c4c99af04603b62d7e44f6f4daeb33e0daeccc696008c0b1d62f6f5cebbb3262
url=https://storage.openvinotoolkit.org/repositories/open_model_zoo/public/2022.1/anti-spoof-mn3/anti-spoof-mn3.onnx
check_model() { printf '%s  %s\n' "$checksum" "$target" | sha256sum --check --status; }

case ${1:-} in
  --check) check_model; printf 'presentation_model_status: verified_experimental\n'; exit 0 ;;
  --i-understand-experimental-model) ;;
  *) printf 'Usage: %s --check | --i-understand-experimental-model\nRead docs/presentation-attack-defense.md first.\n' "$0"; exit 2 ;;
esac
if [[ -f $target ]] && check_model; then
  printf 'presentation_model_status: verified_experimental\n'; exit 0
fi
if [[ -e $target || -L $target ]]; then
  printf 'Refusing to overwrite an existing, unverified model: %s\n' "$target" >&2; exit 1
fi
mkdir -p -- "$model_dir"
temporary=$(mktemp "$model_dir/.presentation-download.XXXXXX")
trap 'rm -f -- "$temporary"' EXIT
curl --fail --location --proto '=https' --proto-redir '=https' --tlsv1.2 \
  --connect-timeout 10 --max-time 120 "$url" -o "$temporary"
printf '%s  %s\n' "$checksum" "$temporary" | sha256sum --check --status
chmod 0600 "$temporary"
ln -- "$temporary" "$target"  # no-clobber publication in the same directory
printf 'presentation_model_status: downloaded_verified_experimental\n'
printf 'This does not enable authentication or establish spoof resistance.\n'
