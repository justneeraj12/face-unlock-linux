#!/usr/bin/env bash
set -euo pipefail

daemon="${1:-./build/daemon/face-unlockd}"
key_tool="${2:-./build/daemon/face-unlock-key-tool}"
template_tool="${3:-./build/daemon/face-unlock-template-tool}"
client="${4:-./scripts/test-socket-client.sh}"

echo "[test-daemon-metadata] Starting daemon metadata integration test"

if [[ ! -x "$daemon" ]]; then
  echo "ERROR: daemon not executable: $daemon"
  exit 1
fi

if [[ ! -x "$key_tool" ]]; then
  echo "ERROR: key tool not executable: $key_tool"
  exit 1
fi

if [[ ! -x "$template_tool" ]]; then
  echo "ERROR: template tool not executable: $template_tool"
  exit 1
fi

if [[ ! -x "$client" ]]; then
  echo "ERROR: socket client not executable: $client"
  exit 1
fi

tmp_home="$(mktemp -d)"
tmp_runtime="$(mktemp -d)"
daemon_log="$(mktemp)"

cleanup() {
  if [[ -n "${daemon_pid:-}" ]]; then
    kill "$daemon_pid" 2>/dev/null || true
    wait "$daemon_pid" 2>/dev/null || true
  fi

  rm -rf "$tmp_home"
  rm -rf "$tmp_runtime"
  rm -f "$daemon_log"
}

trap cleanup EXIT

export HOME="$tmp_home"
export USER="face-unlock-test-user"
export XDG_RUNTIME_DIR="$tmp_runtime"

socket_path="$XDG_RUNTIME_DIR/face-unlock.sock"

echo "temp_home: $HOME"
echo "temp_runtime: $XDG_RUNTIME_DIR"

echo
echo "[test-daemon-metadata] Create dev key and placeholder template"
"$key_tool" create-dev-key --i-understand-dev-key-risk --overwrite
"$template_tool" create-placeholder --i-understand-placeholder --overwrite --use-dev-key

echo
echo "[test-daemon-metadata] Start daemon socket-only mode"
"$daemon" --serve >"$daemon_log" 2>&1 &
daemon_pid="$!"

for _ in $(seq 1 50); do
  if [[ -S "$socket_path" ]]; then
    break
  fi
  sleep 0.1
done

if [[ ! -S "$socket_path" ]]; then
  echo "ERROR: daemon socket was not created"
  echo "daemon log:"
  cat "$daemon_log"
  exit 1
fi

echo "socket_status: present"

echo
echo "[test-daemon-metadata] Reject stalled client without wedging daemon"
stalled_response="$(python3 - "$socket_path" <<'PY'
import socket
import sys
import time

client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
client.settimeout(2.0)
client.connect(sys.argv[1])
time.sleep(0.9)
chunks = bytearray()
while b"\n" not in chunks:
    chunk = client.recv(1024)
    if not chunk:
        break
    chunks.extend(chunk)
client.close()
print(bytes(chunks).decode("utf-8", errors="replace").strip())
PY
)"
if [[ "$stalled_response" != *'"reason":"client_request_timeout"'* ]]; then
  echo "ERROR: stalled client was not rejected safely"
  echo "$stalled_response"
  exit 1
fi
ping_after_stall="$("$client" ping)"
if [[ "$ping_after_stall" != *'"status":"ok"'* ]]; then
  echo "ERROR: daemon did not recover after stalled client"
  echo "$ping_after_stall"
  exit 1
fi
echo "stalled_client_status: rejected"
echo "post_stall_ping_status: ok"

echo
echo "[test-daemon-metadata] Query template_status metadata"
response="$("$client" template_status)"

echo "response: $response"

check_contains() {
  local needle="$1"

  if [[ "$response" != *"$needle"* ]]; then
    echo "ERROR: response missing: $needle"
    echo "$response"
    echo
    echo "daemon log:"
    cat "$daemon_log"
    exit 1
  fi
}

check_contains '"template":"present"'
check_contains '"enrollment":"placeholder"'
check_contains '"key":"present"'
check_contains '"decryptability":"possible_with_dev_key"'
check_contains '"key_storage":"local_development_key_file"'
check_contains '"template_decrypt":"ok"'

echo
echo "[test-daemon-metadata] Query detector_status metadata"
detector_response="$("$client" detector_status)"
echo "detector_response: $detector_response"

if [[ "$detector_response" != *'"op":"detector_status"'* ]]; then
  echo "ERROR: detector_status response missing op"
  exit 1
fi

if [[ "$detector_response" != *'"detector":"noop"'* ]]; then
  echo "ERROR: detector_status response missing noop detector"
  exit 1
fi

if [[ "$detector_response" != *'"faces_detected":0'* ]]; then
  echo "ERROR: detector_status response missing faces_detected 0"
  exit 1
fi

if [[ "$detector_response" != *'"detector_ms":'* ]]; then
  echo "ERROR: detector_status response missing detector_ms"
  exit 1
fi

if [[ "$detector_response" != *'"detections":[]'* ]]; then
  echo "ERROR: noop detector_status response missing empty detections"
  exit 1
fi

echo
echo "[test-daemon-metadata] Query lockscreen_policy metadata"
lockscreen_response="$("$client" lockscreen_policy)"
echo "lockscreen_response: $lockscreen_response"

for expected in \
  '"op":"lockscreen_policy"' \
  '"maximum_candidates":3' \
  '"deadline_ms":2800' \
  '"illumination_settle_ms":200' \
  '"low_quality_counts_as_candidate":false' \
  '"illumination_owner":"lock_screen"' \
  '"password_fallback":true'; do
  if [[ "$lockscreen_response" != *"$expected"* ]]; then
    echo "ERROR: lockscreen_policy response missing: $expected"
    exit 1
  fi
done

echo
echo "[test-daemon-metadata] Stop daemon"
kill "$daemon_pid"
wait "$daemon_pid" 2>/dev/null || true
daemon_pid=""

echo
echo "daemon_metadata_test_status: ok"
