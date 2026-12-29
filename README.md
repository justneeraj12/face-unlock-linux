# face-unlock-linux

[![Build](https://github.com/justneeraj12/face-unlock-linux/actions/workflows/build.yml/badge.svg)](https://github.com/justneeraj12/face-unlock-linux/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/justneeraj12/face-unlock-linux?include_prereleases)](https://github.com/justneeraj12/face-unlock-linux/releases)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Ubuntu%2024.04%20%7C%2026.04-orange.svg)](docs/development-setup.md)
[![Status](https://img.shields.io/badge/status-v0.2.0--beta.2-yellow.svg)](docs/project-status.md)

CPU-first, local-only face recognition infrastructure for Linux.

The product goal is a lightweight add-on that users can install, open, enroll
with a guided head-turn flow, and use without depending on CUDA, discrete GPU
drivers, or cloud services. Intel and AMD laptop CPUs are the primary runtime
target.

> Security hold: a photograph unlocked the installed beta.2 during local testing.
> Face authentication on the development machine is now disabled. Development
> code adds an experimental CPU anti-spoof check, but its effectiveness is not
> validated. Use password-only unlocking; do not treat this beta as a strong
> authentication factor. [Incident and evaluation plan](docs/presentation-attack-defense.md).

![Guided face unlock setup](docs/assets/guided-setup.png)

The development UI is now a short guided flow: **Get ready → Scan → Save**.
One direction at a time, automatic capture, and a separate profile check. Help,
diagnostics, and deletion are tucked away in settings. The Nocturne colors stay;
the face animation is deferred. This simpler UI is newer than the published
v0.2.0-beta.2 package below.

## Developer beta

`v0.2.0-beta.2` includes guided enrollment, encrypted profiles, bounded CPU face
verification, the Nocturne scanner, and a responsive Qt app. Authentication
starts disabled. Setup requires a live match before offering a separate PAM
review. Use Hyprlock 0.9.8+ for automatic PAM startup with its session-lock fixes;
native fingerprint authentication must be disabled for immediate PAM startup.

For development-only installation on Ubuntu 24.04 or 26.04 (Intel/AMD x86_64).
The published beta.2 installer predates this security hold: do not enable its
face authentication or accept its PAM integration offer.

```bash
curl --proto '=https' --tlsv1.2 -fsSL https://raw.githubusercontent.com/justneeraj12/face-unlock-linux/v0.2.0-beta.2/install.sh | bash
```

The [installer](install.sh) selects the matching Ubuntu package, checks the
release checksum, asks before installing, and opens interactive setup. To
inspect it first, download it and run `bash install.sh --dry-run`.

Setup preserves your selected camera and backs up configuration. For an
external camera, run `face-unlock-setup --camera 1`. Diagnostics are available
with `face-unlock-doctor`; **Help & settings → Test face unlock** makes a bounded
camera attempt without changing PAM.

Download the package matching the Ubuntu release from
[GitHub Releases](https://github.com/justneeraj12/face-unlock-linux/releases),
inspect it, then install it:

    dpkg-deb -I ./face-unlock-linux_*_amd64.deb
    sudo apt install ./face-unlock-linux_*_amd64.deb

The package installs `face-unlockd`, `face-unlock-enroll`, the desktop launcher,
the minimal PAM module, and development helpers. It does not download model
weights, start a service, or modify PAM. Follow the
[beta release notes](docs/releases/v0.2.0-beta.2.md) for the test flow.

## Product direction

The intended experience is simple:

1. Install the package.
2. Open the enrollment GUI.
3. Look at the camera and slowly turn left, right, up, and down.
4. Let the local CPU build an encrypted multi-pose face profile.
5. Keep password or PIN fallback available for every login.

Enrollment does not fine-tune a neural network. Pretrained CPU models process
many frames, reject poor or duplicate samples, and build a compact user profile
from normalized embeddings.

Development setup now stops after guided enrollment with authentication disabled.
It does not offer PAM activation during the security hold. The published beta.2
setup predates this restriction and must not be used to enable face unlocking.
See the [feature delivery checklist](docs/beta-delivery.md) for every requested
feature and its current boundary.

## Project map

```mermaid
mindmap
  root((face-unlock-linux))
    User experience
      One-command install goal
      Guided Qt enrollment
      Password or PIN fallback
      Forget Me deletion
    CPU face pipeline
      YuNet detection
      Five facial landmarks
      SFace embeddings
      Multi-pose profile
      Intel and AMD laptops
    Security boundary
      Tiny PAM client
      Per-user daemon
      UNIX socket peer checks
      Fail closed
      Encrypted templates
    Privacy
      Local-only processing
      No telemetry
      No raw image logs
      Explicit biometric consent
    Engineering
      C++17 runtime
      Python prototypes
      Qt6 GUI
      CTest and CI
      Debian packaging
```

## Current status

| Area | Current implementation |
|---|---|
| Platform | Ubuntu 24.04 and 26.04 LTS, x86_64 |
| Daemon | C++17 per-user process |
| Camera | on-demand OpenCV/V4L2 lease; one-shot and manual loop diagnostics |
| Detection | CPU YuNet in C++; noop and Haar fallbacks |
| Detection output | boxes, confidence, five landmarks, latency |
| Recognition | native quality gates and conservative configurable CPU matcher |
| Enrollment | daemon-owned five-pose training, independent held-out validation, and encrypted commit |
| Profile builder | C++ and Python; versioned encrypted round-trip tested |
| IPC | UNIX socket with mode 0600 and peer credential checks |
| PAM | minimal C IPC client with bounded timeout |
| Templates | libsodium-encrypted native profiles; development key tooling only |
| GUI (development) | Three-step Qt6 setup, automatic pose capture, held-out check, explicit save, and settings for diagnostics/deletion |
| Authentication (development) | required experimental anti-spoof gate; up to three bounded scans, then password for that caller's lifetime; 2.8 s overall deadline; camera release before success |
| Lock screen | guarded Hyprlock PAM integration; automatic PAM startup on 0.9.8+ with native fingerprint auth off; live session testing still required |
| Lock-screen visuals / low light | Optional plain Hyprlock status label on the development branch; animations deferred, illumination unfinished |
| Presentation-attack defense | experimental CPU classifier and no-save evaluator implemented; spoof resistance unvalidated; local face authentication disabled |
| Packaging | GUI-inclusive Ubuntu 24.04/26.04 packages, checksums, one-command installer, upgrade-aware setup |

The Qt enrollment flow is connected to the daemon and profiles must pass an
independent held-out check before commit. The current phase is calibration,
hardware validation, and native lock-surface integration. See [project status](docs/project-status.md)
and the [roadmap](ROADMAP.md).

## Delivery path

```mermaid
flowchart LR
    Foundation["Foundation<br/>daemon, IPC, PAM boundary, crypto"] --> Runtime["Current phase<br/>C++ CPU recognition and profiles"]
    Runtime --> Enrollment["Guided enrollment<br/>daemon operations and Qt progress"]
    Enrollment --> Hardening["Security hardening<br/>thresholds, liveness, recovery"]
    Hardening --> Packaging["Daily-use packaging<br/>models, service, reversible opt-in"]
    Packaging --> Integration["Desktop integration<br/>sudo, lock screen, login"]
    Integration --> Stable["v1.0 review<br/>accuracy, rollback, external audit"]

    classDef complete fill:#d5f5e3,stroke:#1e8449,color:#111
    classDef active fill:#fff3cd,stroke:#b7950b,color:#111
    classDef planned fill:#eaecee,stroke:#626567,color:#111

    class Foundation complete
    class Runtime complete
    class Enrollment complete
    class Hardening,Packaging,Integration active
    class Stable planned
```

Green is implemented foundation, yellow is active work, and gray is planned.

## Architecture

```mermaid
flowchart LR
    User((Desktop user))
    Password["Password or PIN fallback"]

    subgraph Clients["User-facing clients"]
        GUI["Qt enrollment GUI"]
        PAMService["sudo, lock screen, or login"]
        PAM["pam_face_unlock.so<br/>tiny C IPC client"]
    end

    subgraph Daemon["face-unlockd - normal user process"]
        IPC["UNIX socket<br/>mode 0600"]
        Peer["SO_PEERCRED policy"]
        Camera["On-demand camera lease"]
        Frame["Latest frame<br/>memory only"]
        YuNet["YuNet CPU detector"]
        SFace["SFace CPU embedding"]
        Matcher["Quality gates and profile scoring<br/>conservative threshold"]
        Decision["Explicit auth decision<br/>fail closed"]
        Crypto["Encrypted per-user profile<br/>development key"]
    end

    User --> GUI
    User --> PAMService
    PAMService --> PAM
    PAM -->|"bounded local request"| IPC
    GUI -->|"enrollment operations"| IPC
    IPC --> Peer
    Peer --> Decision

    Camera --> Frame
    Frame --> YuNet
    YuNet -.->|"landmarks"| SFace
    SFace -.-> Matcher
    Crypto -.-> Matcher
    Matcher -.-> Decision

    Decision -->|"success or failure"| PAM
    PAMService --> Password

    classDef implemented fill:#d5f5e3,stroke:#1e8449,color:#111
    classDef planned fill:#eaecee,stroke:#626567,color:#111

    class GUI,PAMService,PAM,IPC,Peer,Camera,Frame,YuNet,SFace,Matcher,Crypto,Decision implemented
```

Solid connections are implemented infrastructure. The GUI drives enrollment but
does not receive camera frames. Authentication stays disabled in default config
until setup completes enrollment and a live validation.

The PAM module never opens the camera or loads a model. Heavy work stays in the
unprivileged daemon. The socket uses mode 0600 and SO_PEERCRED checks.

Read the [architecture](docs/architecture.md) and
[threat model](docs/threat-model.md) before changing authentication behavior.

For the Ubuntu 26/Hyprlock boundary, see [Hyprland integration](docs/hyprland.md).

## CPU model baseline

The development baseline is:

- version-selected YuNet: 2022mar on OpenCV 4.6, 2023mar on newer OpenCV 4.x
- SFace 2021dec for alignment and embeddings
- OpenCV DNN backend
- OpenCV CPU target
- no required CUDA, TensorRT, OpenCL, or vendor GPU runtime

Download pinned model files and verify their SHA-256 checksums:

    ./scripts/download-cpu-models.sh

The files are placed under models/ and ignored by Git.

Camera-free benchmark on an Intel i5-12500H with Ubuntu 24.04 and OpenCV 4.6:

| Operation | Development result |
|---|---:|
| Python YuNet 320x320 p50 | about 3.8 ms |
| Python SFace 112x112 p50 | about 9.9 ms |
| C++ YuNet blank-frame smoke inference | about 6.6 ms |
| C++ SFace 112x112 p50 / p95 | about 10.1 / 12.6 ms |
| Python benchmark peak RSS | about 277 MB |

A first on-device camera lease measurement opened the MSI laptop camera in
about 205-207 ms and delivered its first 640x480 frame in about 842-970 ms.
That range is a two-run development observation, not a compatibility claim.

These measurements validate runtime cost only. They do not measure recognition
accuracy, liveness, thermal behavior, or end-to-end authentication.

Run the benchmark locally:

    python3 python/benchmark_cpu_models.py --iterations 100

The daemon caps OpenCV at four CPU threads by default (configurable 1–8) and
warms the inference graphs before exposing its socket. A December 2026 local
100-iteration synthetic SFace run measured 8.45 ms p50 / 12.95 ms p95 with four
threads. Scanner rendering averaged 2.08 ms at 960×540 over 300 frames, capped
at 20 FPS when active. These are component measurements, not unlock latency;
see the [benchmark record](docs/benchmarks/beta2-local.md).

Measure cold camera access without saving frames:

    ./scripts/benchmark-camera-lease.sh --camera 0

Run the live score-only pipeline benchmark without saving frames:

    ./scripts/benchmark-native-verification.sh --camera 0 --iterations 20

## Developer quickstart

Clone and enter the repository:

    git clone https://github.com/justneeraj12/face-unlock-linux.git
    cd face-unlock-linux

Install development dependencies with an explicit confirmation prompt:

    ./setup-dev.sh

Download the CPU models:

    ./scripts/download-cpu-models.sh

Build and test:

    ./scripts/build.sh
    ./scripts/test.sh
    ./scripts/audit-dependencies.sh

Run the C++ YuNet smoke test:

    ./build/daemon/face-unlock-detector-selftest --yunet-model models/face_detection_yunet.onnx

Run the daemon with camera, CPU YuNet, and CPU SFace:

    ./build/daemon/face-unlockd --camera 0 --detector yunet --detector-model models/face_detection_yunet.onnx --recognizer-model models/face_recognition_sface_2021dec.onnx --daemon

In another terminal:

    ./scripts/test-socket-client.sh ping
    ./scripts/test-socket-client.sh camera_status
    ./scripts/test-socket-client.sh detector_status
    ./scripts/test-socket-client.sh enrollment_status
    ./scripts/test-socket-client.sh enrollment_start
    ./scripts/test-socket-client.sh enrollment_capture
    ./scripts/test-socket-client.sh auth

Enrollment capture accepts at most one qualified sample per request. The auth
request fails closed until `authentication_enabled` is explicitly set after
enrollment.

## Interactive one-command setup

After installing a package built from current source, run:

    face-unlock-setup

From a source build, run:

    ./scripts/face-unlock-setup.sh

The command downloads checksum-pinned CPU models, writes a fail-closed user
configuration, starts the user daemon, opens guided enrollment, and performs a
live authentication check. Only after an explicit match that reports the camera
released does it offer the guarded Hyprlock diff/apply flow. A failed check
disables authentication again and never changes PAM.

Use `--dry-run` to inspect resolved paths without changing files or services.
Current Hyprlock PAM integration still requires the lock screen to invoke PAM;
automatic scanning immediately when the lock appears needs reviewed native or
D-Bus support in Hyprlock.

## Guided enrollment prototype

```mermaid
flowchart LR
    Consent["Explicit consent"] --> Frames["Live camera frames"]
    Frames --> Detect["YuNet face detection"]
    Detect --> Embed["SFace align and embed"]
    Embed --> Filter["Quality and duplicate filters"]
    Filter --> Pose{"Pose coverage"}
    Pose --> Center["Center"]
    Pose --> Left["Left"]
    Pose --> Right["Right"]
    Pose --> Up["Up"]
    Pose --> Down["Down"]

    Center --> Profile["Normalized pose centroids"]
    Left --> Profile
    Right --> Profile
    Up --> Profile
    Down --> Profile

    Profile --> Validate["Independent held-out<br/>pose checks"]
    Validate --> Encrypt["Encrypt and atomically commit"]
    Encrypt --> Ready["Profile enrolled<br/>ready for live validation"]

    classDef implemented fill:#d5f5e3,stroke:#1e8449,color:#111

    class Consent,Frames,Detect,Embed,Filter,Pose,Center,Left,Right,Up,Down,Profile,Validate,Encrypt,Ready implemented
```

The native daemon and Qt client implement this enrollment pipeline. Held-out
samples are scored and discarded rather than added to the stored centroids.
Authentication remains disabled until the setup flow passes live validation.

Run it with:

    python3 python/prototype_enroll_cpu.py --i-understand-biometric-risk

It guides the user through center, left, right, up, and down poses. It keeps
frames, aligned crops, and embeddings in memory and writes no biometric profile.

## Enrollment GUI

Build the optional Qt6 GUI:

    ./scripts/build-gui.sh

Run it:

    ./build-gui/gui/face-unlock-enroll

The GUI shows one head-turn direction and a short quality hint, then performs a
second consistency check and asks you to save the encrypted profile. Camera
frames never enter the GUI. See [guided setup](docs/gui.md) for privacy,
cancellation, and tests.

Render the setup screen without a display server:

    env -u QT_QPA_PLATFORMTHEME QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion \
      ./build-gui/gui/face-unlock-enroll --render-window setup.png

The optional [Hyprlock status label](docs/hyprland.md#simple-status-label) uses
the locker's own text surface, not a Qt overlay. It never authenticates or
unlocks anything. Guarded PAM setup remains a separate, explicit opt-in.

## Fail-closed authentication flow

```mermaid
sequenceDiagram
    actor User
    participant Service as PAM service
    participant Module as pam_face_unlock.so
    participant Daemon as face-unlockd
    participant Camera
    participant Pipeline as YuNet + SFace + checks
    participant Profile as Encrypted profile
    participant Password as Password or PIN fallback

    User->>Service: Authentication request
    Service->>Module: pam_sm_authenticate
    Module->>Daemon: Local auth request with timeout
    Daemon->>Daemon: Verify peer credentials and retry limits

    alt Authentication disabled or inputs invalid
        Daemon-->>Module: Explicit fail-closed reason
        Module-->>Service: PAM_AUTH_ERR
        Service->>Password: Continue to fallback
    else Native authentication enabled
        Daemon->>Camera: Open on demand and read fresh frames
        Camera-->>Daemon: Frame or camera error
        Daemon->>Pipeline: Detect, align, embed, and quality gate
        Daemon->>Profile: Decrypt and compare
        alt Two qualified frames match
            Daemon->>Camera: Close and clear frames
            Daemon-->>Module: Explicit success
            Module-->>Service: PAM_SUCCESS
        else Any check fails or times out
            Daemon-->>Module: Explicit failure
            Module-->>Service: PAM_AUTH_ERR
            Service->>Password: Continue to fallback
        end
    end
```

The current RGB pipeline does not provide liveness or presentation-attack
resistance. Multi-frame agreement is a stability check, not spoof protection.

No detector result by itself can authenticate a user. Camera, model, profile,
quality, threshold, liveness, peer-policy, and timeout checks must all succeed.
Any missing or invalid state falls back to password or PIN.

## Safety model

Authentication software can lock users out. This project therefore requires:

- password or PIN fallback
- fail-closed behavior on every error
- no raw image or embedding logs
- encrypted per-user templates
- local-only processing
- explicit opt-in for development auth
- explicit review, backup, confirmation, and rollback for PAM changes
- a minimal dependency set inside the PAM module

Development-only switches:

    FACE_UNLOCK_DEV_ALLOW=1
    FACE_UNLOCK_ALLOW_ROOT_AUTH=1

They must never be enabled as production authentication defaults.

Do not edit sudo, common-auth, GDM, SDDM, or LightDM PAM files manually. Use
only the documented fake PAM flow while developing. Read
[PAM safety](docs/pam-safety.md) and
[sudo apply and rollback](docs/sudo-apply-and-rollback.md).

## Testing

Fast local checks:

    ./scripts/check-scripts.sh
    ./scripts/check-docs.sh
    ./scripts/check-json.sh
    ./scripts/build.sh
    ./scripts/test.sh
    ./scripts/audit-dependencies.sh

Full verification and package inspection:

    ./scripts/verify-local.sh

CTest covers crypto, key/template handling, daemon metadata, fail-closed auth
reasons, detector backends, CPU profile construction, enrollment parsing, and
offscreen scanner rendering. Camera-dependent quality and accuracy evaluation
remain manual work.

Testing another laptop? Submit a privacy-safe
[hardware compatibility report](https://github.com/justneeraj12/face-unlock-linux/issues/new?template=hardware_report.yml).

The dependency audit ensures pam_face_unlock.so does not link OpenCV, Qt,
Torch, CUDA, TensorRT, Python, or libsodium.

## Repository layout

| Path | Purpose |
|---|---|
| daemon/ | C++ camera, detector, IPC, crypto, and template tools |
| pam/ | minimal C PAM IPC module |
| gui/ | optional Qt6 enrollment application |
| python/ | CPU model, enrollment, and evaluation prototypes |
| models/ | model provenance notes; weights are ignored |
| schemas/ | metadata schemas and examples |
| scripts/ | build, test, model, packaging, and safety helpers |
| packaging/ | systemd and package assets |
| docs/ | architecture, security, development, and release documentation |
| .github/ | CI workflows and contribution templates |

Generated directories such as build/, build-gui/, .venv/, local models, keys,
templates, captures, and evaluation output are excluded by .gitignore.

## Documentation

Start with the [documentation index](docs/README.md).

Most useful references:

- [Current project status](docs/project-status.md)
- [Architecture](docs/architecture.md)
- [CPU face profile](docs/cpu-face-profile.md)
- [C++ detector backends](docs/daemon-detector-scaffold.md)
- [Configuration](docs/configuration.md)
- [Testing](docs/testing.md)
- [Threat model](docs/threat-model.md)
- [Lock-screen authentication policy](docs/lock-screen-auth.md)
- [PAM safety](docs/pam-safety.md)
- [Key management](docs/key-management.md)
- [Packaging](docs/packaging.md)

## Contributing

Small, reviewable changes are preferred. Security-sensitive changes must
explain failure behavior, privacy impact, test coverage, and rollback.

Read [CONTRIBUTING.md](CONTRIBUTING.md),
[SECURITY.md](SECURITY.md), and
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

## License

Apache License 2.0. See [LICENSE](LICENSE).
