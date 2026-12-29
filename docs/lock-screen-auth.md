# Lock-screen authentication policy

This document defines the bounded authentication policy intended for a future
session-locker integration, with Hyprlock as the primary current target. The
policy controller and on-demand camera lease are implemented and tested.
Biometric matching is connected to the daemon `auth` operation. Screen
illumination is not connected. Automatic PAM startup depends on the reviewed
[Hyprlock configuration](hyprland.md). The development branch also offers an
optional [plain status label](hyprland.md#simple-status-label); it cannot unlock.

## Policy

A native lock-screen batch has these development defaults. Authentication stays
disabled on the development machine after confirmed photo acceptance; the
[experimental presentation gate](presentation-attack-defense.md) is not validated.

| Setting | Default |
|---|---:|
| Scan windows | 3 maximum, 500 ms each |
| Qualified identity candidates | 3 maximum per window |
| Matching frames required | 2 within the same window |
| End-to-end deadline | 2800 ms |
| Face-region mean luma | 35–225/255 |
| Password fallback | After batch; earlier for errors/spoof/deadline |

A candidate must pass detection, quality, and the experimental presentation
check before identity scoring. Rejected quality frames still consume their scan
window's time. One camera lease spans the batch. A private caller-lifetime
reservation prevents fresh scan batches on PAM retries and daemon restart; a
password-start notification does not clear it. A new locker process receives a
fresh budget. This is not proof of password success or a global account lockout.

```mermaid
stateDiagram-v2
    [*] --> ReserveBatch
    ReserveBatch --> Password: caller already used batch
    ReserveBatch --> Scanning: reservation persisted
    Scanning --> Scanning: fresh frame within window
    Scanning --> NextScan: window or candidate limit
    NextScan --> Scanning: fewer than three scans
    NextScan --> Password: three scans exhausted
    Scanning --> Password: spoof, error, or total deadline
    Scanning --> CameraClosed: two matching live-classified frames
    CameraClosed --> PAMResult: release confirmed before deadline
    CameraClosed --> Password: release timeout
```

## Planned low-light illumination (not connected)

The daemon must never change display brightness or draw over the lock screen.
Only the active session-locker component can present a temporary neutral
illumination surface. Under Hyprland this requires native Hyprlock support. The
planned handshake is:

1. The daemon reports that the scene is below the low-light threshold.
2. The lock-screen component displays its illumination surface.
3. It acknowledges that the surface is visible.
4. The controller ignores frames during the 200 ms camera-exposure settling
   interval.
5. Authentication resumes with newly captured frames.
6. The surface is removed immediately after success, fallback, cancellation,
   or timeout.

This design does not require changing the user's saved brightness setting.
Screen illumination is an accessibility-sensitive feature and must have a
user-visible opt-out.

## Camera lifecycle requirement

The production integration must acquire the camera only for an active
lock-screen attempt and release it on every terminal path:

- explicit match success
- three scan windows exhausted
- deadline reached
- password-entry cancellation, when a native locker integration is implemented
- lock screen closes
- daemon, model, profile, or camera error

Daemon mode now starts with the camera closed. `lockscreen_start` creates a new
lease generation, clears every stale frame, opens the OpenCV/V4L2 source, and
reports cold-open and first-frame latency. Camera open and first-frame warm-up
each have a 1500 ms policy limit. The 2800 ms authentication deadline covers
cold startup, quality gating, and matching. The handle and in-memory frame are
released on every terminal path and before success is returned.

`lockscreen_cancel` and `lockscreen_password_started` request immediate release.
The latter records `password_started` as the terminal reason. The release call
waits up to 500 ms and reports failure honestly if a blocking driver call has
not returned. OpenCV/V4L2 open and read calls are not themselves interruptible,
so stronger kernel-level cancellation bounds remain a production hardening
item.

## Protocol capability

A same-user client can query:

    ./scripts/test-socket-client.sh lockscreen_policy

The response exposes protocol version 1 and the policy constants. It reports:

    "implementation_status":"pam_ready"
    "lockscreen_rendering":false
    "illumination_implemented":false

This operation is read-only. It cannot illuminate the screen or unlock a
session.

Camera-lifecycle development operations are:

    ./scripts/test-socket-client.sh lockscreen_start
    ./scripts/test-socket-client.sh camera_status
    ./scripts/test-socket-client.sh lockscreen_password_started

They require same-user socket access and manage camera lifetime only. The
separate `auth` operation owns its own bounded camera lease and returns the
explicit match decision. A privacy-safe local measurement is available with:

    ./scripts/benchmark-camera-lease.sh --camera 0

## Security boundary

A future Hyprlock-native component may render status and illumination, but it
must not decide whether a face matched. The daemon owns biometric evaluation,
uses a bounded request, and returns an explicit decision. Password input must
cancel face processing immediately, and password or PIN fallback must remain
available.

The initial desktop target is an already-running Hyprland session protected by
Hyprlock. Hyprlock 0.9.8+ can start PAM immediately when native fingerprint
authentication is off; guarded setup requires this version's startup fixes.
See [Hyprland integration](hyprland.md). Display-manager or greetd login is a
separate integration with a different trust and process model.
