# GUI enrollment app

The optional Qt6 app is a same-user client of the daemon enrollment protocol.
It does not load models or open the camera itself.

## Current flow

```mermaid
flowchart LR
    Consent[Explicit consent] --> Start[Start enrollment]
    Start --> Capture[Automatic capture requests]
    Capture --> Feedback[Pose and quality feedback]
    Feedback --> Training{Training poses ready?}
    Training -->|no| Capture
    Training -->|yes| Validate[Held-out pose checks]
    Validate -->|retry| Capture
    Validate -->|all pass| Closed[Daemon closes camera]
    Closed --> Confirm[Confirm encrypted save]
    Confirm --> Commit[Commit profile]
```

The app provides:

- consent gating
- automatic capture requests every 300 ms
- center, left, right, up, and down guidance
- training/validation progress, accepted-sample count, held-out score, quality reason, luma, sharpness, and latency
- manual capture and progress refresh controls
- cancellation with sample erasure
- explicit confirmation before encrypted commit
- profile, manifest, and local-key deletion through Forget Me

The GUI does not receive or save camera frames. A live preview remains planned.

The enrollment surface includes a lightweight Nocturne-style face-field
scanner. A full rectangular matrix of pins deforms into facial relief instead
of drawing a detached face mask. The relief follows normalized yaw and pitch
telemetry already present in enrollment status, while camera frames remain
inside the daemon.

It is a QPainter raster widget with precomputed geometry, batched depth groups,
and a coarse 20 FPS timer that runs only during collection or validation. It
does not use blur, shaders, OpenGL, CUDA, or a discrete GPU. The timer stops
while idle or hidden. Set `FACE_UNLOCK_REDUCE_MOTION=1` to disable animation.

## Requirements

Build:

    ./scripts/build-gui.sh

Start a CPU-only enrollment daemon:

    ./build/daemon/face-unlockd \
      --camera 0 \
      --detector yunet \
      --detector-model models/face_detection_yunet.onnx \
      --recognizer-model models/face_recognition_sface_2021dec.onnx \
      --daemon

Launch:

    ./build-gui/gui/face-unlock-enroll

The daemon must already be running. Missing YuNet, SFace, camera, or socket
requirements are shown as fail-closed recovery messages.

## Privacy and storage

Committed files are:

    ~/.local/share/face-unlock/template.enc
    ~/.local/share/face-unlock/enrollment.json
    ~/.local/share/face-unlock/template.key

Forget Me first cancels any active enrollment, then asks for confirmation before
removing all three files. It does not modify PAM, sudo, a display manager, or
lock-screen configuration.

The local key file is development key storage, not the final production key
design.

## Authentication safety

Refreshing GUI status does not send an `auth` request because qualified
non-matches consume retry attempts. Enrollment alone never enables
authentication; the guarded setup flow changes that setting only after a live
validation.

## Tests

Run the headless enrollment response parser regression:

    ./build-gui/gui/face-unlock-enroll --self-test-enrollment-json

Run the offscreen scanner regression or render a preview:

    env -u QT_QPA_PLATFORMTHEME QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion \
      ./build-gui/gui/face-unlock-enroll --self-test-scanner
    env -u QT_QPA_PLATFORMTHEME QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion \
      ./build-gui/gui/face-unlock-enroll --render-scanner scanner.png
    env -u QT_QPA_PLATFORMTHEME QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion \
      ./build-gui/gui/face-unlock-enroll --benchmark-scanner 300

The GUI CI workflow builds the app and runs both tests. Core daemon enrollment
behavior is covered separately by `enrollment_session`, `profile_storage`,
`enrollment_controller`, and `enrollment_protocol` CTests.

## Remaining work

- privacy-safe live preview design
- accessibility and real-camera usability testing
- production key management
- calibrated verification thresholds and liveness evaluation
