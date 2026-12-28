# Configuration

face-unlock-linux supports an optional per-user config file.

## Config path

Default path:

    ~/.config/face-unlock/config.json

## Current supported fields

Example:

    {
      "camera_index": 0,
      "cpu_threads": 4,
      "detector_backend": "noop",
      "detector_model_path": "",
      "recognizer_model_path": "",
      "max_auth_attempts": 3,
      "authentication_enabled": false,
      "authentication_threshold": 0.50,
      "authentication_timeout_ms": 2800,
      "authentication_required_matches": 2
    }

## camera_index

The camera index used by the daemon when no --camera argument is provided.

Default:

    0

Command-line arguments override config.

Example:

    ./build/daemon/face-unlockd --camera 1 --daemon

## max_auth_attempts

The maximum authentication attempts setting.

Current status:

- parsed by daemon
- printed at startup
- enforced by the in-memory auth retry state

Default:

    3

Allowed range:

    1 through 10

After the limit is reached, the counter resets following a 30-second cooldown
or an explicit password-start/cancel event.

## Write default config

Use:

    ./scripts/write-default-config.sh

The script asks for confirmation before writing:

    ~/.config/face-unlock/config.json

The config file is written with mode:

    0600

## Safety

Default auth remains fail-closed because `authentication_enabled` defaults to
false. The setup flow changes it only after enrollment and disables it again if
live validation fails.

Development auth is still controlled separately by:

    FACE_UNLOCK_DEV_ALLOW=1

Development auth must never be used as real authentication.

## Auth attempt enforcement

max_auth_attempts is now enforced by the daemon auth operation.

Default:

    3

Behavior:

- qualified non-matching auth requests increment an in-memory counter
- missing inputs, camera errors, and quality-only failures do not consume it
- when the counter reaches max_auth_attempts, later auth requests return too_many_attempts
- successful auth resets the counter
- password fallback, daemon restart, or the 30-second cooldown resets it

Password fallback remains available throughout.

## CPU budget

`cpu_threads` defaults to four and accepts 1–8. The daemon caps this at the
available CPU count and warms YuNet/SFace on synthetic inputs before opening its
socket. `face-unlockd --opencv-version` reports the native runtime version so
setup selects the correct model even when Python OpenCV is absent or different.

Setup preserves the selected camera, CPU budget, stricter threshold, and unknown
settings. It creates a private configuration backup, uses unique atomic writes,
and resets the request policy to the tested beta limits. Run
`face-unlock-setup --camera 1` to explicitly select a different camera.

## Native authentication fields

`authentication_enabled` must be true before encrypted-profile matching can
run. `authentication_threshold` accepts 0.363 through 0.95; 0.50 is the
conservative uncalibrated default. `authentication_timeout_ms` accepts 500
through 5000 ms, and `authentication_required_matches` accepts one through
three qualified frames. The shipped setup uses 2800 ms and two matches.

These values are development defaults, not measured false-accept or
presentation-attack guarantees. Do not lower the threshold for a release
without a documented calibration dataset and threat review.

## detector_backend

The daemon supports a detector_backend config field.

Supported values depend on the OpenCV components available at build time:

- noop is always available and remains the default
- haar is an optional baseline
- yunet is the CPU real-detector candidate

Example:

    {
      "camera_index": 0,
      "detector_backend": "noop",
      "max_auth_attempts": 3
    }

Unsupported values cause daemon startup to fail safely.

## Haar detector backend

If built with OpenCV objdetect support, the daemon may support:

    "detector_backend": "haar"

Haar is a baseline detector only.

Unsupported detector backends fail safely at startup.

## detector_model_path

YuNet requires an explicit readable ONNX model path.

CLI example:

    ./build/daemon/face-unlockd --detector yunet --detector-model models/face_detection_yunet.onnx --serve

Config example:

    {
      "camera_index": 0,
      "detector_backend": "yunet",
      "detector_model_path": "/absolute/path/to/face_detection_yunet.onnx",
      "max_auth_attempts": 3
    }

The daemon fails closed at startup when YuNet is selected without a model path
or when the model cannot be read or loaded. Command-line values override config.


## recognizer_model_path

Native enrollment requires an explicit readable SFace ONNX model path.

CLI example:

    ./build/daemon/face-unlockd --detector yunet --detector-model models/face_detection_yunet.onnx --recognizer-model models/face_recognition_sface_2021dec.onnx --daemon

Config example:

    {
      "camera_index": 0,
      "detector_backend": "yunet",
      "detector_model_path": "/absolute/path/to/face_detection_yunet.onnx",
      "recognizer_model_path": "/absolute/path/to/face_recognition_sface_2021dec.onnx",
      "max_auth_attempts": 3
    }

The recognizer uses the OpenCV DNN CPU target. If a configured model cannot be
read or loaded, daemon startup fails closed. Without a recognizer model, daemon
status operations remain available but `enrollment_start` returns
`recognizer_unavailable`.
