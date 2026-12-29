# Project Status

The current release is v0.2.0-beta.3, with guided enrollment, live preview,
bounded CPU authentication and experimental presentation checks. Setup is
enrollment-only. This is not production-ready biometric authentication.

Security hold, 2026-12-28: the developer reported a photo unlocking beta.2.
Local authentication is disabled. Beta.3 has a required
experimental CPU presentation gate, three-scan caller-lifetime budget, and
lighting/appearance evaluation tooling; these have not established spoof
resistance. See [the incident and test plan](presentation-attack-defense.md).

## Current focus

The current phase is validating and benchmarking the native CPU authentication
pipeline:

- YuNet detection is already implemented in C++
- SFace alignment and embedding are implemented in C++ and Python
- multi-pose profile construction and score-only matching exist in C++ and Python
- daemon enrollment sessions and encrypted profile commit are implemented
- the Qt GUI drives consent-gated enrollment and encrypted commit
- the Qt GUI has a three-step setup, a live preview, one pose direction at a time,
  and settings-only diagnostics; face animations are deferred
- independent held-out samples gate storage for every pose
- a conservative matcher requires two matching qualified frames
- each request is bounded to three independent scan windows and 2.8 seconds
- the camera must close before success is returned
- setup leaves authentication disabled during the security hold

The next release gates are on-device positive/negative testing, threshold
calibration, presentation-attack evaluation, and live locker/password validation.
See the complete [feature delivery checklist](beta-delivery.md).

## Implemented

### Runtime and IPC

- C++17 per-user daemon
- OpenCV camera probe, manual loop, and on-demand lease thread
- per-generation latest-frame memory store with stale-frame clearing,
  move-based publication, and notification-driven fresh-frame delivery
- UNIX socket under the user runtime directory
- socket mode 0600
- SO_PEERCRED peer checks
- bounded newline-delimited requests and complete bounded response writes
- stalled-client rejection with post-timeout recovery coverage
- same-user policy
- explicit development-only root auth peer policy
- bounded failed-attempt state
- caller-lifetime reservation prevents repeated scan batches after password fallback
- deterministic lock-screen policy and on-demand camera lifecycle operations
- clean signal handling

### CPU face pipeline

- pinned, checksum-verified YuNet and SFace models
- OpenCV CPU target with no required CUDA runtime
- C++ YuNet detector loaded once at daemon startup
- bounding boxes, confidence, five landmarks, and detector latency
- C++ and Python SFace alignment and normalized embeddings
- guided center/left/right/up/down enrollment prototype
- duplicate sample rejection and pose coverage
- C++ and Python pose centroids and score-only matching tests
- native one-face, landmark, exposure, sharpness, size, and confidence gates
- fail-closed detection-to-profile diagnostic scoring pipeline
- strict versioned profile payload with bounded parsing
- libsodium encrypted profile round-trip test
- daemon-owned enrollment start, capture, status, cancel, and commit operations
- bounded enrollment camera lease with release on ready, cancel, failure, or commit
- atomic 0600 encrypted profile, development key, and manifest writes
- held-out pose validation with storage-layer enforcement and manifest evidence
- camera-free latency benchmark
- fail-closed encrypted-profile authentication controller
- multi-frame agreement and conservative configurable cosine threshold
- camera release before authentication success
- deterministic positive, negative, profile-error, and unsafe-policy tests

### PAM and safety

- minimal C PAM socket client
- one monotonic four-second connect/write/read deadline with partial-I/O handling
- server UID validation, reentrant account lookup and no environment UID override
- complete flat response validation; only native match plus camera release succeeds
- late inference and ended camera leases fail closed
- fail-closed missing socket, timeout, and error behavior
- heavy dependency audit
- fake PAM test flow
- guarded sudo planning, backup, apply, and rollback scripts
- guarded Hyprlock PAM planning, apply refusal, backup, and rollback tooling
- four-second Hyprlock PAM budget for cold camera startup and bounded matching

### Storage and GUI

- libsodium encryption scaffold
- development key and placeholder template tools
- decryptability metadata without plaintext output
- Qt6 consent-gated enrollment controls, asynchronous bounded IPC, automatic sampling,
  pose guidance, quality feedback, and an explicit live authentication test
- no scanner or animation timer in normal setup; experimental renderer retained as a developer tool
- explicit camera-release acknowledgement before showing camera-off or successful cancellation
- optional native Hyprlock text label with short-lived, non-authoritative scan metadata
- separately confirmed encrypted commit and complete local profile/key Forget Me flow
- GUI-inclusive CPack Debian packages, desktop launcher, and systemd user service assets
- interactive `face-unlock-setup` enrollment; auth activation suspended during the security hold
- pinned one-command Ubuntu installer, release checksums and package-install CI
- preserved camera/custom settings, configuration backup, interruption rollback
- read-only `face-unlock-doctor` diagnostics

## Not implemented

- calibrated acceptance thresholds
- validated liveness or presentation-attack defense (classifier integration is experimental)
- production key management
- production sudo authentication
- Hyprlock illumination and password-typing cancellation; scanner animation deferred
- display-manager integration
- automatic, production-safe PAM configuration

## Authentication behavior

Normal authentication remains fail-closed. It returns
`authentication_disabled` unless configuration explicitly enables the native
controller. Setup enables it only after enrollment, then requires a live match
before offering Hyprlock PAM integration. Requests with a qualified non-match
consume one of three attempts; configuration, profile, camera, and quality-only
failures do not.

The following flags exist only for controlled development:

    FACE_UNLOCK_DEV_ALLOW=1
    FACE_UNLOCK_ALLOW_ROOT_AUTH=1

They are not production features.

## Performance baseline

On the current Intel i5-12500H development laptop with synthetic inputs:

- Python YuNet 320x320 p50 is about 3.8 ms
- Python SFace 112x112 p50 is about 9.9 ms
- C++ YuNet blank-frame smoke inference is about 6.6 ms
- C++ SFace 112x112 p50 is about 10.1 ms and p95 is about 12.6 ms
- Python benchmark peak RSS is about 277 MB
- two local cold-camera observations reached open in about 205-207 ms and the
  first 640x480 frame in about 842-970 ms

These values are implementation baselines, not authentication or accuracy
claims. Real-camera latency, thermal behavior, false accepts, false rejects, and
spoof resistance still require measurement.

## Supported development environment

Primary CI and development target:

- Ubuntu 24.04 and 26.04 LTS
- x86_64
- GCC or Clang with C++17
- OpenCV 4.6-compatible APIs
- Intel and AMD laptop CPUs
- no required discrete GPU

Other Linux distributions and architectures are not yet validated.

## Safe usage boundary

Safe today:

- building and testing locally
- running camera and detector diagnostics
- running the daemon enrollment flow with development key storage
- querying daemon metadata
- testing the PAM module with the fake PAM service
- building and inspecting packages

Not safe as a daily authentication replacement:

- removing password fallback
- enabling development auth as a real factor
- treating RGB face detection as liveness
- manually editing production PAM files
- treating opt-in beta lock-screen integration as a reviewed production factor
- relying on ordinary RGB matching as spoof-resistant liveness

See the [roadmap](../ROADMAP.md) for the remaining implementation gates.
