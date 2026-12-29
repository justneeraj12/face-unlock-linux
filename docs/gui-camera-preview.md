# GUI Camera Preview

The guided enrollment screen displays a small mirrored preview while collecting
and checking samples. It uses the daemon's existing camera lease, not a second
camera connection. No photos or video are saved.

## Current status

The camera opens only after consent and **Start face scan**. The preview updates
with the existing 300 ms capture requests; slow requests are coalesced rather
than queued indefinitely. Pose instructions and quality feedback remain visible.
On cancellation, completion, or error the displayed frame is cleared. The GUI
requires a camera-release acknowledgement before reporting that the camera is off.

## Protocol and limits

`enrollment_capture` remains metadata-only. The GUI explicitly requests
`enrollment_capture_preview` over the same owner-only UNIX socket. An active
enrollment can return these additional fields:

```json
{
  "preview_format": "rgb888",
  "preview_width": 160,
  "preview_height": 120,
  "preview_rgb_base64": "<base64 RGB pixels>"
}
```

Aspect ratio is preserved, with a maximum of 160×120 pixels and 76,800 base64
characters. No compressed-image decoder is involved. Only this operation has a
128 KiB response allowance; other GUI operations retain the 64 KiB limit.
The GUI validates state, format, integer dimensions, canonical base64 and exact
pixel length before creating an owned image. Invalid previews show a waiting
message, not the previous frame. Normal pose/quality validation is unchanged.

## Privacy boundary

Frames exist temporarily in both daemon and GUI memory. Preview bytes are
removed before updating diagnostic text or the last-response snapshot. Normal
core dumps are disabled in both application entry points. These measures do not
guarantee erasure of every Qt/OpenCV allocation, prevent screen capture by the
desktop, or protect against a process controlling the same user account.

The socket is mode 0600 and requires the same UID for enrollment; root's optional
auth-only policy cannot request a preview. There is no per-GUI secret within the
same-UID trust boundary. Preview is unavailable before enrollment, during
authentication, and after the session ends. The GUI never opens the camera itself.

## Tests

Camera-free controller tests cover opt-in delivery and absence before/after a
session. GUI tests use a synthetic color gradient, validate malformed image
fields, and check that the preview clears before Save. Transport tests cover
fragmented larger replies and the separate size limits. No real face image is
needed for these tests. See [guided setup](gui.md#tests-and-previews).
