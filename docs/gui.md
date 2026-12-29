# Guided setup

The Qt6 app presents one instruction at a time. Beta.3 adds a small live mirrored
preview to help follow the head-turn directions.

## Flow

```mermaid
flowchart LR
    Ready[Get ready and consent] --> Scan[Follow the head-turn directions]
    Scan --> Check[Repeat a short check]
    Check --> Save[Review and save]
    Save --> Done[Return to setup]
    Scan --> Cancel[Cancel and close camera]
    Check --> Cancel
```

1. **Get ready.** Lighting and positioning guidance, privacy summary, explicit
   consent. The camera stays off until Start face scan is pressed.
2. **Scan.** One head-turn instruction, a live preview, one progress bar, and a short quality
   hint. Samples are collected automatically. A second pass checks consistency;
   it is not neural-network training. Cancel setup stays available.
3. **Save.** After the daemon confirms camera release, an explicit Save face
   profile button authorizes encrypted storage and replacement of any old profile.
   Done closes the app and returns to the terminal setup flow.

The normal screen has no tabs, pose checklist, manual capture controls, metrics
dashboard, face animation, or animation timer. Help & settings contains privacy,
diagnostics, an explicit camera authentication test, and Forget face profile.
Opening the app or refreshing diagnostics never requests authentication.

The Nocturne colors remain; the experimental pin-field renderer is retained only
in developer preview/benchmark commands. Animation work is deferred.

## Run

    ./scripts/build-gui.sh
    ./build-gui/gui/face-unlock-enroll

Run `face-unlock-setup` for model installation, daemon setup and enrollment.
Setup leaves authentication disabled during the security hold; it does not
offer PAM activation. The GUI alone does not enable authentication.
Update both GUI and daemon together: the guided flow requires the daemon's
`camera_released` acknowledgement before reporting camera-off or completing a
cancellation. An old service must be upgraded/restarted through setup.

## Privacy and recovery

Frames stay in memory. During enrollment only, the daemon sends a bounded
160×120 RGB preview to the GUI; it is never included in diagnostics or saved.
See [preview limits and privacy](gui-camera-preview.md).
Committed files remain:

    ~/.local/share/face-unlock/template.enc
    ~/.local/share/face-unlock/enrollment.json
    ~/.local/share/face-unlock/template.key

Forget face profile confirms the exact files, cancels enrollment, and only then
deletes the profile, manifest and local development key. Deletion is permanent;
it does not modify password or PAM configuration. Experimental presentation
checking is not validated spoof protection, and key storage is not production-ready.

Cancel and window-close use asynchronous IPC. Late capture/start replies cannot
restart collection after cancellation. If camera release cannot be confirmed,
the app says so and offers a retry; the daemon's bounded lease remains the last
safeguard if the service becomes unreachable. Saving cannot be undone by closing
the window after the save request has already reached the daemon.

The window is resizable down to 420×480; the content scrolls when needed. Buttons
remain outside the scroll area. Keyboard focus, labelled controls, plain text
status, and a named progress bar are provided. Screen-reader and real-camera
usability testing are still needed.

## Lock-screen status

See [Hyprlock integration](hyprland.md#simple-status-label). The optional native
label displays scan, recognition, failure, or password fallback without an
overlay window. Only Hyprlock/PAM can unlock; the GUI is never a lock surface.
After success the desktop appears immediately instead of waiting for an animation.

## Tests and previews

    ctest --test-dir build-gui --output-on-failure
    env -u QT_QPA_PLATFORMTHEME QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion \
      ./build-gui/gui/face-unlock-enroll --render-window setup.png

`gui_guided_setup` exercises actual buttons against a local fake daemon: no
camera-on-launch, consent gating, pose and validation progress, explicit save,
save retry, cancellation during start, close during start, malformed responses,
release-failure recovery, and refusal to take over another active enrollment.
No camera, face image, or biometric profile is used. To render all fixture states:

    env -u QT_QPA_PLATFORMTHEME QT_QPA_PLATFORM=offscreen QT_STYLE_OVERRIDE=Fusion \
      ./build-gui/gui/face-unlock-gui-flow-selftest build-gui/guided-ui

`gui_async_client` and `gui_enrollment_json` cover transport and response parsing.
`gui_scanner_widget` continues to cover the parked experimental renderer.
