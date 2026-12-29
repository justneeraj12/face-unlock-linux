# Hyprland and Hyprlock

Hyprland is the primary desktop-integration development target on Ubuntu 26.04.
The core daemon, Qt enrollment app, encrypted profiles, and PAM client remain
desktop-independent.

Security hold, 2026-12-28: after successful live unlocking, a photograph also
unlocked the development laptop. Face authentication was disabled in user
configuration without changing PAM. Keep password-only unlocking while the
[experimental defense is evaluated](presentation-attack-defense.md).

## Verified development environment

The compatibility baseline currently exercised locally is:

- Ubuntu 26.04.1 LTS, x86_64
- Linux 7.0
- Hyprland 0.53.3
- Hyprlock 0.9.8 installed locally; guarded automatic PAM setup requires 0.9.8+
- OpenCV 4.10
- GCC 15 and CMake 4.2

Ubuntu 24.04 with OpenCV 4.6 remains in the CI matrix.

## Current boundary

Hyprlock authenticates through `/etc/pam.d/hyprlock`. On the verified Ubuntu
package, the service delegates password authentication through:

    auth include login

The safe proposed addition is placed before that fallback:

    auth sufficient pam_face_unlock.so timeout_ms=4000
    auth include login

A failed face request therefore continues to the existing password stack.
Published beta.2 setup offered this change after a genuine-face match, which
was insufficient security evidence. Development setup now leaves auth disabled
and does not offer PAM activation. The separate guarded tools still print exact
diffs and require typed confirmations; do not use them to bypass the security hold.

Hyprlock's PAM behavior changed after the original 0.9.2 integration notes.
In [0.9.8's PAM implementation](https://github.com/hyprwm/hyprlock/blob/v0.9.8/src/auth/Pam.cpp),
authentication starts immediately unless native fingerprint authentication is
enabled, which defers PAM until input. The
[0.9.8 core](https://github.com/hyprwm/hyprlock/blob/v0.9.8/src/core/hyprlock.cpp)
initializes authentication after acquiring the session lock. Guarded setup
requires 0.9.8+ to include these startup fixes. With `auth:pam:enabled = true`,
`auth:pam:module = hyprlock`, and native fingerprint auth off, a face request can
therefore run on lock appearance. A failed bounded request falls through to the
existing password stack. Live verification is still required on the actual
locker configuration; source inspection is not a substitute for it.

Password-typing cancellation and screen illumination need a separate native
integration. Killing the locker or injecting unlock signals is never part of
this setup. Face animations are deferred; the development branch offers an
optional plain-text status label instead.

Hyprlock protects an already-running session. Greetd, SDDM, GDM, and other
login/greeter paths are separate integrations and are not enabled by this work.

## Simple status label

New after beta.2: [face-unlock-status.conf](../packaging/hyprlock/face-unlock-status.conf)
is an optional snippet for an existing Hyprlock 0.9.8+ configuration. It displays:

- Scanning for a face… 1/3, 2/3, or 3/3 during a bounded native request.
- More light needed or Reduce glare when the quality gate rejects exposure.
- Face recognized after a native match with confirmed camera release.
- Enter password to unlock after the scan batch, any terminal error/spoof
  rejection, or when the daemon is unavailable/disabled or status is absent.

“Face recognized” deliberately does not say “Unlocked”: only Hyprlock knows
whether the complete PAM stack succeeded. On success it dismisses the lock
screen immediately; there is no extra success animation or delay.

Development authentication performs up to three bounded scan windows in one PAM
request, using one camera lease. The entire request remains bounded to 2.8 s by
default. A suspected spoof, error, or deadline can fall back earlier. Following
failure, subsequent PAM requests from that Hyprlock process require password;
there is no cooldown that reopens the camera. The reservation survives daemon
restart. Only a new caller process gets a new budget. This display-only label
does not initiate authentication or implement password-typing cancellation.

The daemon atomically publishes only a state and boot-clock expiry in a mode-0600
`$XDG_RUNTIME_DIR/face-unlock-scan-status` file. The native `face-unlock-lock-status`
helper reads at most 128 bytes and outputs fixed text. It rejects unsafe files,
symlinks, invalid states, and expired metadata. It opens no socket or camera,
loads no model, and is never read by PAM or the daemon as authentication input.
Status is recent daemon activity, not proof that a particular lock session has
unlocked. Missing metadata safely shows the password instruction.

The helper measured [1.31 ms p50 per launch locally](benchmarks/lock-status-local.md),
excluding Hyprlock rendering and shell overhead.

The optional snippet runs this small binary once per second through Hyprlock's
[native command-label support](https://github.com/hyprwm/hyprlock/blob/v0.9.8/src/renderer/widgets/IWidget.cpp).
This is not a zero-cost or instantaneous event channel: short states may pass
between updates. Scanning expires after four seconds, recognition after one
second, and failure/fallback after at most 30 seconds. No animation loop runs.

The next package installs the snippet at
`/usr/share/face-unlock-linux/hyprlock/face-unlock-status.conf` and the helper at
`/usr/bin/face-unlock-lock-status`. For a source build, substitute the helper's
absolute build path in a reviewed copy of the snippet. Adding a `source` line
to your own locker config is a separate opt-in; the installer does not do it.
Review position and monitor placement against your existing theme first.
The label does not install PAM or start face authentication. Live Hyprlock
rendering and password fallback still need testing on the actual desktop.

## Nocturne integration

The companion `custom_theme_ubuntu` project now includes a display-only
`lock-face-status` wrapper and a shared status label in all ten lock styles.
The label follows the theme accent and survives the configuration regeneration
that Nocturne performs before locking. Existing password inputs are unchanged.
Its isolated `scripts/test-face-unlock-integration.py` renders every style and
checks helper fallback without locking a session or opening a camera.

On the development laptop, the updated package, user daemon, and Nocturne label
are installed. On 2026-12-28, guided enrollment was committed and a live CPU
match succeeded with two matching frames in 1,496 ms; camera release was confirmed.
After explicit approval, the Hyprlock-only PAM addition was installed with a
root-owned backup. `pamtester -v hyprlock USER authenticate` then succeeded without
password input, and the camera was again confirmed closed.

The developer subsequently reported successful real lock-screen unlocking, then
photo acceptance. Authentication is now disabled; the historical functional
success must not be interpreted as security validation. The replacement
presentation classifier and scan-budget logic have automated tests, not a new
live lock-screen acceptance result. Theme installation alone does not enable auth.

## Read-only planning

Inspect the installed service and generate a proposed diff:

    ./scripts/plan-hyprlock-pam-install.sh

The planner prints:

- the exact target
- the proposed insertion point and diff
- the backup path
- the rollback command
- the automatic-unlock limitation

It never writes under `/etc`.

The guarded installer is also dry-run by default:

    ./scripts/apply-hyprlock-pam-install.sh

Its `--apply` mode requires the multiarch PAM module, daemon socket, explicit
biometric success, recognizable password fallback, and typed confirmation. It
explicitly rejects `dev_allow_camera_ready` success and refuses to apply unless
the daemon returns a non-development biometric success.

Rollback tooling is prepared for future controlled tests:

    ./scripts/rollback-hyprlock-pam.sh /etc/pam.d/hyprlock.face-unlock-backup.TIMESTAMP

## Regression test

The dry-run regression operates only on a temporary PAM fixture:

    ./scripts/test-hyprlock-dry-run.sh

It verifies both planners, checks the proposed line, and proves the fixture hash
did not change.

## Low-light illumination

Only the active session locker can safely draw a bright neutral surface over a
Wayland session lock. The daemon may request illumination and wait for an
acknowledgement, but it must not change saved brightness, draw an overlay, or
unlock the compositor itself. Hyprlock support therefore needs a native status
and illumination channel before this feature can be enabled.

## Safety status

Safe today:

- build and run the daemon and enrollment GUI under Hyprland
- run CPU model tests and benchmarks
- inspect the Hyprlock PAM plan
- run fixture-only dry-run tests

Configured locally but disabled after photo acceptance:

- the optional Hyprlock face PAM line; password fallback remains active

Not enabled by this integration:

- unattended PAM modification
- greetd or display-manager login integration
- low-light lock-surface illumination
