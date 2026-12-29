# Changelog

All notable changes to face-unlock-linux will be documented in this file.

This project follows a lightweight changelog format inspired by Keep a Changelog.

## Unreleased

## v0.2.0-beta.3 - 2026-12-28

- Add an opt-in 160×120 mirrored enrollment preview over the existing camera
  lease, with strict RGB payload bounds, no image logging, and clearing on exit.
- Reject unsafe key/template ownership and permissions, nonregular input files,
  and symlink profile-parent directories; wipe temporary storage buffers on errors.
- Disable normal daemon/GUI core dumps and add authenticated-encryption
  correctness, unsafe-storage, preview, and response-limit regression tests.
- Show “Failed · Enter password to unlock” after the final unsuccessful scan.
- Record confirmed local photo acceptance in beta.2 and disable authentication
  on the development machine; do not claim this is fixed by classifier integration.
- Keep development setup enrollment-only: never enable auth, run an auth test,
  or offer PAM activation during the security hold, even with an existing model path.
- Limit native authentication to three independent scan windows in one camera
  lease, then require password for the caller's lifetime, including PAM retries
  and daemon restarts. Password-start messages cannot reset that budget.
- Require a pinned experimental CPU presentation classifier before identity
  matching; missing models, invalid outputs, and suspected spoofs fail closed.
- Add clipping-aware lighting quality checks, clear light/glare/password status,
  and a consent-gated no-save evaluator with lighting and appearance labels.
- Document model provenance, license-review gap, CPU execution measurements,
  and the held-out spoof/appearance evaluation required before activation.
- Fix Ubuntu 26.04 user-service startup failing with 218/CAPABILITIES when
  ProtectKernelModules is combined with NoNewPrivileges; retain NoNewPrivileges
  and add a real user-manager sandbox smoke test using a camera-free command.
- Replace the enrollment dashboard with Get ready, Scan/check, and Save steps.
  Move diagnostics, the manual auth test, privacy, and deletion into settings.
- Remove the pin-field animation from normal setup; retain its developer previews.
- Handle late replies after cancel and asynchronous window-close safely. Require
  explicit camera-release acknowledgement; report slow camera closure honestly.
- Add an optional Hyprlock-native text label and tiny native status reader.
  Display scanning, recognized, failed, or password fallback without camera access
  or unlock authority. Installed PAM and locker configuration remain untouched.
- Add guided-widget, cancellation, camera-release, status-file, and fallback tests.

## v0.2.0-beta.2 - 2026-12-28

### Release delivery

- Pinned one-command Ubuntu installer with release checksums and package identity checks.
- Installed-package smoke tests before release publication; declared setup dependencies.
- Read-only diagnostics, async GUI transport, coalesced capture requests, live auth test.
- Configuration backups, camera/setting preservation, native OpenCV model selection,
  service restart on upgrade, and rollback when live validation is interrupted.
- Four-thread OpenCV default and one-time model warm-up before serving requests.
- PAM checks the daemon UID, uses reentrant account lookup, rejects environment
  UID overrides and accepts only a complete native match with camera release.
- Late inference and expired leases cannot succeed; additional auth, PAM transport,
  async GUI and setup-upgrade regression coverage.
- Hyprlock documentation corrected for current automatic PAM behavior; guarded
  apply requires 0.9.8+ for upstream session-lock startup fixes.

### Added

- Bounded CPU authentication controller using encrypted multi-pose profiles,
  native quality gates, two-frame agreement, and a three-candidate limit.
- Camera-release-before-success invariant with deterministic positive and
  negative controller tests.
- Three-attempt limit with a 30-second cooldown instead of a daemon-lifetime
  lockout.
- Interactive `face-unlock-setup` flow for pinned models, user service,
  enrollment, live validation, and guarded Hyprlock opt-in.

### Changed

- Camera delivery is notification-driven during authentication and avoids
  repeatedly copying an unchanged frame; capture also moves the newest frame
  into the in-memory store and requests a one-frame backend buffer where
  supported.
- Camera startup prefers V4L2 and falls back to another available OpenCV
  backend. The user service now honors `camera_index` from configuration.
- PAM uses one four-second monotonic budget across connect, partial write, and
  complete response read instead of applying the timeout to each step.
- The setup flow requires the encrypted template, key, and enrollment manifest
  before it can enable authentication.
- Authentication is controlled by explicit fail-closed configuration and stays
  disabled by default.
- Hyprlock PAM timeout is four seconds to cover cold camera startup plus the
  bounded 2.8-second authentication request.
- New enrollment held-out validation uses the same conservative 0.50 cosine
  floor as default authentication.
- Enrollment uses a 10-second rolling GUI heartbeat instead of erasing progress
  at a fixed deadline, uses a laptop-camera-tolerant pitch band, and exposes
  live normalized yaw/pitch diagnostics.

### Security

- Daemon requests and responses are size- and time-bounded, operations must be
  the first JSON field, stalled clients are rejected, and raw requests are no
  longer logged.
- Config and manifest reads use the bounded no-symlink file reader; temporary
  profile keys and plaintext are explicitly wiped on status paths.
- The systemd user unit adds a restrictive umask and additional kernel/control
  group hardening while keeping PAM installation opt-in.

## v0.2.0-beta.1 - 2026-10-02

### Added

- Ubuntu 24.04/26.04 build, GUI, package, and release matrices.
- OpenCV-version-aware YuNet selection with pinned 2022mar and 2023mar models.
- Guarded Hyprlock PAM plan, apply, rollback, and no-write regression tooling.
- Debian multiarch PAM installation and binary-derived package dependencies.
- CPU-only YuNet and SFace Python prototypes.
- Guided multi-pose face-profile builder and synthetic benchmark.
- Pinned model downloader with SHA-256 verification.
- C++ YuNet detector with boxes, confidence, five landmarks, and latency.
- YuNet daemon configuration and camera-free integration tests.
- C++ CPU SFace alignment, normalized embeddings, cosine similarity, and a
  camera-free benchmark self-test.
- Versioned C++ five-pose face profiles, strict bounded parsing, score-only
  matching, and libsodium encrypted round-trip tests.
- Deterministic lock-screen attempt policy with a one-second deadline, three
  qualified candidates, low-light illumination handshake, immediate password
  cancellation, and explicit fallback metadata.
- On-demand OpenCV/V4L2 camera leases with stale-frame clearing, separate
  open/warm-up bounds, first-frame and cold-open timing, automatic release,
  explicit password cancellation, fake-camera tests, and a no-save benchmark.
- Native frame-quality gates and a detection-to-profile diagnostic pipeline
  that reports similarity and per-stage latency while explicitly prohibiting
  authentication decisions.
- Privacy-safe live YuNet/SFace/profile plumbing benchmark that closes the
  camera before inference and persists no biometric data.
- Daemon-owned five-pose enrollment sessions with same-user start, capture,
  status, cancel, and commit operations.
- Bounded enrollment camera leases, native quality and pose gates, encrypted
  profile persistence, camera-failure erasure, and fail-closed protocol tests.
- Qt enrollment client with explicit consent, automatic sampling, five-pose
  guidance, quality/latency feedback, cancellation, and confirmed encrypted commit.
- Forget Me now removes the encrypted profile, manifest, and local key; daemon
  panel refresh no longer consumes an authentication retry.
- Independent held-out enrollment validation for every pose, with score-only
  evidence, GUI progress, storage-layer commit enforcement, and manifest checks.
- Lightweight dot-matrix face scanner with batched Qt raster drawing, adaptive
  animation, reduced-motion support, deterministic rendering, and CI coverage.
- GUI-inclusive Ubuntu 24.04 and 26.04 beta packages with a desktop launcher,
  scalable icon, exact runtime dependencies, and install smoke tests.
- Privacy-safe hardware compatibility issue form for community testing.

### Changed

- YuNet now loads once at daemon startup and runs only on detector requests.
- OpenCV DNN is explicitly built and targeted for CPU inference.
- Project version advanced to the v0.2.0 developer beta series.
- README, roadmap, project status, documentation index, and component READMEs
  were consolidated around the CPU-first implementation plan.
- Debian runtime metadata now includes detector and DNN libraries.
- Encrypted template and development-key writes are atomic and durable; storage
  reads reject symlinks, non-regular files, and files larger than 1 MiB.

### Removed

- Obsolete repository-skeleton project log.
- Empty placeholder tests directory; active tests are CTest and scripts.

## v0.1.1-alpha

See docs/releases/v0.1.1-alpha.md.


### Added

- Guarded sudo PAM apply and rollback scripts.
- sudo root-peer policy opt-in with FACE_UNLOCK_ALLOW_ROOT_AUTH.
- sudo dry-run regression test.
- Optional sudo dry-run mode in local verification.
- sudo troubleshooting documentation.
- Dependency audit documentation and script.
- Required script inventory checker.
- Release artifact workflow.
- GitHub labels bootstrap script.
- GitHub milestones bootstrap script.
- GitHub starter issues bootstrap script.
- CODEOWNERS review routing.
- Expanded pull request security checklist.
- Model candidate issue template.
- GUI scaffolds for:
  - Forget Me
  - brightness assist
  - pose slots
  - quality checklist
  - camera preview placeholder
- Enrollment manifest format scaffold.
- Enrollment manifest JSON validator.
- Model evaluation planning docs.
- Candidate model shortlist.
- Python model evaluation harness scaffold.
- Model evaluation metrics format.
- Model evaluation metrics validator.
- Placeholder enrollment manifest writer.
- Daemon enrollment manifest status reporting.
- Development key management scaffold.
- Development-key encrypted placeholder template support.
- Key/template integration self-test.
- Daemon key/decryptability metadata reporting.
- Explicit daemon template_status operation.
- Daemon metadata integration test.
- Key-aware auth failure reasons.
- Auth reason integration test.

### Changed

- README refactored into a cleaner project front page.
- CI now uses shared dependency audit and script inventory checks.
- CI validates enrollment manifest and model evaluation metrics examples.
- Local verification now includes script inventory, JSON, manifest, metrics, tests, dependency audit, and package inspection.
- Root-owned sudo auth peers are disabled by default and must be explicitly enabled.
- Placeholder template status now reports decryptability metadata.
- Daemon auth failures now distinguish:
  - template_missing
  - template_not_decryptable
  - key_missing
  - template_decrypt_failed
  - matcher_not_implemented

### Security

- PAM module dependency audit remains enforced.
- sudo integration remains guarded and rollback-focused.
- Development auth remains explicitly opt-in and non-production.
- Root sudo peer auth is explicitly opt-in.
- Template/key tooling avoids printing plaintext or key material.
- Integration tests use temporary HOME and XDG_RUNTIME_DIR where possible.

## v0.1.0-alpha

### Added

- Initial infrastructure prototype.
- C++ user daemon with OpenCV camera probe.
- Camera loop mode and camera worker thread.
- UNIX domain socket server.
- Socket permissions set to 0600.
- SO_PEERCRED peer credential logging.
- same-UID socket policy.
- fail-closed auth operation.
- max auth attempt enforcement.
- development-only auth gate.
- minimal C PAM IPC module.
- fake PAM service testing.
- fake PAM install/remove scripts.
- systemd user service install/remove scripts.
- sudo PAM inspection and dry-run planning.
- libsodium encrypted template storage scaffold.
- crypto self-test.
- encrypted placeholder template CLI.
- placeholder enrollment manifest scaffold.
- Python safe capture prototype.
- Python embedding prototype.
- TorchScript export stub.
- optional LibTorch loader scaffold.
- optional Qt enrollment GUI scaffold.
- CTest support.
- GitHub Actions build workflow.
- CPack Debian package skeleton.
- local verification script.
- release preparation script.

### Security

- No real biometric authentication.
- Default auth fails closed.
- No real PAM service files are modified automatically.
- Password fallback remains required for safe testing.
- Raw biometric data is ignored by Git and not saved by default.
