#!/usr/bin/env bash
set -euo pipefail

# Pinned to the release carrying this installer. No floating 'latest' binary.
release="v0.2.0-beta.3"
dry_run=false
setup=true
for argument in "$@"; do
  case "$argument" in
    --dry-run) dry_run=true ;;
    --no-setup) setup=false ;;
    --help|-h)
      echo "Usage: bash install.sh [--dry-run] [--no-setup]"
      echo "Install the matching Ubuntu beta package, then launch interactive setup."
      exit 0 ;;
    *) echo "Unknown argument: $argument"; exit 2 ;;
  esac
done

for required in curl sha256sum dpkg dpkg-deb; do
  command -v "$required" >/dev/null || { echo "Missing command: $required"; exit 1; }
done
. /etc/os-release
if [[ "${ID:-}" != ubuntu || ! "${VERSION_ID:-}" =~ ^(24\.04|26\.04)$ ||
      "$(dpkg --print-architecture)" != amd64 ]]; then
  echo "This beta provides packages for Ubuntu 24.04/26.04 amd64 only."
  exit 1
fi
package="face-unlock-linux_${release}_ubuntu-${VERSION_ID}_amd64.deb"
base="https://github.com/justneeraj12/face-unlock-linux/releases/download/$release"
echo "Release: $release"
echo "Package: $base/$package"
echo "Verification: $base/SHA256SUMS"
echo "Then: sudo apt-get install <verified package>"
[[ "$setup" == true ]] && echo "Then: face-unlock-setup (enrollment only; authentication stays disabled)"
if [[ "$dry_run" == true ]]; then
  echo "Dry run complete. No downloads or changes."
  exit 0
fi
if (( EUID == 0 )); then
  echo "Run this as your desktop user, without sudo. It requests sudo for apt only."
  exit 1
fi
if [[ ! -t 0 && ! -e /dev/tty ]]; then
  echo "Run from an interactive terminal."
  exit 1
fi
read -r -p "Install this experimental beta? [y/N] " answer </dev/tty
[[ "$answer" == y || "$answer" == Y ]] || exit 1

staging="$(mktemp -d /tmp/face-unlock-install.XXXXXX)"
cleanup() {
  rm -f -- "$staging/$package" "$staging/SHA256SUMS"
  rmdir -- "$staging"
}
trap cleanup EXIT
chmod 0755 "$staging"
curl --proto '=https' --tlsv1.2 --fail --location --retry 3 --connect-timeout 15 \
  --max-time 300 "$base/$package" -o "$staging/$package"
curl --proto '=https' --tlsv1.2 --fail --location --retry 3 --connect-timeout 15 \
  --max-time 60 "$base/SHA256SUMS" -o "$staging/SHA256SUMS"
expected="$(awk -v name="$package" '$2 == name {print $1}' "$staging/SHA256SUMS")"
[[ "$expected" =~ ^[0-9a-f]{64}$ ]] || { echo "Missing or ambiguous release checksum"; exit 1; }
actual="$(sha256sum "$staging/$package")"
[[ "${actual%% *}" == "$expected" ]] || { echo "Package checksum mismatch"; exit 1; }
[[ "$(dpkg-deb -f "$staging/$package" Package)" == face-unlock-linux ]]
[[ "$(dpkg-deb -f "$staging/$package" Version)" == 0.2.0~beta3 ]]
[[ "$(dpkg-deb -f "$staging/$package" Architecture)" == amd64 ]]
chmod 0644 "$staging/$package"
sudo apt-get install -- "$staging/$package" </dev/tty
if [[ "$setup" == true ]]; then
  face-unlock-setup </dev/tty
fi
