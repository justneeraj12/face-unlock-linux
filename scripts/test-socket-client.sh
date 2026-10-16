#!/usr/bin/env bash
set -euo pipefail

op="${1:-ping}"

uid_now="$(id -u)"
socket_path="${FACE_UNLOCK_SOCKET_PATH:-${XDG_RUNTIME_DIR:-/run/user/${uid_now}}/face-unlock.sock}"
client_timeout="${FACE_UNLOCK_CLIENT_TIMEOUT_SECONDS:-5.0}"

if [[ ! -S "$socket_path" ]]; then
  echo "socket_not_found: $socket_path"
  echo "start daemon first:"
  echo "  ./build/daemon/face-unlockd --daemon"
  exit 1
fi

python3 - "$socket_path" "$op" "$client_timeout" <<'PY'
import json
import socket
import sys

socket_path = sys.argv[1]
op = sys.argv[2]
timeout = float(sys.argv[3])
if not 0.05 <= timeout <= 30.0:
    raise SystemExit("FACE_UNLOCK_CLIENT_TIMEOUT_SECONDS must be 0.05 through 30")

request = {
    "op": op,
    "client": "test-socket-client",
}

client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
client.settimeout(timeout)
client.connect(socket_path)
client.sendall((json.dumps(request, separators=(",", ":")) + "\n").encode("utf-8"))
chunks = bytearray()
while b"\n" not in chunks:
    chunk = client.recv(4096)
    if not chunk:
        break
    chunks.extend(chunk)
    if len(chunks) > 65536:
        raise SystemExit("daemon response exceeded 65536 bytes")
client.close()

print(bytes(chunks).decode("utf-8", errors="replace").strip())
PY
