# Beta delivery checklist

This tracks the requested product experience against the implementation in
v0.2.0-beta.2 plus development changes explicitly marked below. A green build
is not an accuracy or spoof-resistance evaluation.

| Requested feature | Delivery |
|---|---|
| Intel and AMD CPU runtime, no GPU driver dependency | OpenCV CPU YuNet/SFace; four-thread default. Intel measured locally; AMD hardware validation still needed. |
| One-command install | Pinned installer selects Ubuntu 24.04/26.04 amd64, verifies package checksum, installs and launches setup. |
| GUI guided head turns and progress | Five poses, user-relative pitch calibration, rolling camera lease, quality rejection, held-out validation and encrypted commit. |
| Learn the enrolled user | Builds a multi-pose embedding profile from pretrained models. Does not fine-tune the neural network or save enrollment video. |
| Local privacy and Forget Me | Frames remain in daemon memory; GUI receives pose/quality metadata; confirmed deletion removes profile, manifest and development key. |
| Simple guided UI (development) | Get ready, scan/check, explicit save. Diagnostics and deletion in settings; confirmed camera release; no normal animation timer. |
| Lightweight Nocturne pin-field animation | Deferred by request. Existing renderer is a developer preview only on the development branch. |
| Resemblance to the actual user's face | Current relief is procedural and follows measured yaw/pitch. It is not a reconstruction of the user's facial geometry. |
| Fast camera close and bounded retries | Development: one lease, up to three bounded scan windows, two matching frames within one window, then password for the caller's lifetime. Timeout/spoof/error can fall back earlier. |
| Hyprland unlock on lock appearance | Hyprlock 0.9.8+ starts PAM automatically when native fingerprint auth is off. Guarded PAM setup ships; live locker/password/suspend testing still required. |
| Plain lock status (development) | Optional Hyprlock-native text label: scanning, face recognized, failed, password fallback. Display-only; never an unlock authority. Not applied to the installed locker. |
| Animated scanner on the lock surface | Deferred. The enrollment window is not a lock surface. |
| Dynamic low-light screen illumination while locked | Pending native lock-surface integration with cancellation and brightness restoration. Policy tests exist; no screen brightness is changed by this beta. |
| Immediate cancellation when typing a password | Pending locker-to-daemon input notification. PAM attempts remain bounded and fall through to the password stack. |
| Restart/log-out login | Not provided by the per-user daemon. Pre-login requires a separate privileged service and greeter design. |
| Daily-use spoof resistance | Not established. Beta.2 accepted a photo locally; face authentication is disabled. Experimental CPU anti-spoof integration needs held-out evaluation and review. |

## Release evidence

CI builds and tests both Ubuntu versions, installs each package in a clean
runner, checks the installed version and setup assets, and audits PAM dependencies
before publishing. Release assets include SHA256SUMS. Checksums detect corruption
and identify the release artifact; they are not an independent signature.

Hardware reports should include `face-unlock-doctor --json` and numeric timing
only. Never attach faces, videos, embeddings, templates, or keys.

## Live acceptance before a stable release

Test successful enrollment with glasses/beards and comfortable chin movement,
genuine and nonmatching people, photos and replayed video, bright/dim rooms,
camera unplug/replug and camera-in-use, password fallback, cancel/timeout,
suspend/resume, package upgrades and rollback. Measure false accepts/rejects
and cold end-to-end p50/p95 on Intel and AMD laptops. Do not lower thresholds
to make a demonstration pass.
