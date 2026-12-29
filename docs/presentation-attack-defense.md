# Photo-spoof incident and experimental defense

On 2026-12-28 the developer reported that a photograph unlocked the installed
beta.2 Hyprlock integration. Face authentication on that machine was disabled
in user configuration and the user daemon restarted. PAM was not changed;
the existing password stack remains the way in. This is a confirmed failure,
not a hypothetical limitation. A successful genuine match is not evidence that
the photo vulnerability is fixed.

Development setup now ends after enrollment with authentication disabled. It
does not run an auth request or offer PAM activation, even when an experimental
model was already configured. Published beta.2 setup predates this hold.

Beta.3 requires an experimental presentation-attack check
before identity matching. It has unit tests and a CPU inference benchmark, but
**no measured local spoof-rejection or population-level accuracy yet**. Do not
enable it for routine unlocking based on those engineering tests.

A consented five-second live-face observation produced 3 live and 23 uncertain
frames at the provisional threshold. That is a usability warning, not an
acceptance-rate estimate. Thresholds were not relaxed; the reported photo still
needs evaluation against the replacement classifier. See the
[local observation](benchmarks/presentation-local.md#consented-live-face-observation).

## Authentication path

```mermaid
flowchart LR
    Request["Authenticated IPC peer"] --> Budget["Reserve one batch per caller lifetime"]
    Budget --> Camera["One bounded camera lease"]
    Camera --> Quality["Detection and lighting quality"]
    Quality --> PAD["Experimental presentation check"]
    PAD --> Identity["Aligned SFace embedding and profile match"]
    Identity --> Release["Two matches in the same scan; close camera"]
    Release --> PAM["PAM result; locker owns unlocking"]
    Budget -->|already reserved| Password["Password required"]
    PAD -->|spoof or error| Password
    Identity -->|three scans or deadline| Password
```

One request contains at most three scan windows, each at most 500 ms after the
first fresh frame, with up to three qualified identity candidates per window.
The default overall 2.8 s deadline includes camera startup and inference. Slow
hardware, an unavailable model, or a suspected spoof can require a password
earlier. Low-quality and uncertain frames do not bypass the scan deadline.
Partial matches are not pooled between windows. The camera is opened once and
must be confirmed closed before success.

The daemon reserves the batch before any camera work using a private marker
keyed to the socket peer's kernel PID and process-start ticks. Hyprlock 0.9.8
starts new PAM transactions in the same process after failures, so PAM-handle
state alone would not enforce the limit. The reservation survives daemon
restart; neither waiting 30 seconds nor sending `lockscreen_password_started`
clears it. A new locker process gets a new budget. This is caller-lifetime
tracking, not proof that a password was entered, and is not an account-global
lockout. Existing same-UID code-execution limitations still apply. See the
[threat model](threat-model.md) and
[Hyprlock source](https://github.com/hyprwm/hyprlock/blob/v0.9.8/src/auth/Pam.cpp).

## Candidate selection and provenance

The first evaluation candidate is Open Model Zoo's `anti-spoof-mn3`: a
MobileNetV3 RGB classifier with 3.02 million parameters and a documented
128×128 RGB input. Its two outputs mean live and spoof, in that order. We use
the original ONNX model, the documented per-channel normalization, and OpenCV's
CPU backend; OpenVINO and a GPU are not required. No second softmax is applied.
The upstream model card's benchmark is not an accuracy claim for our webcams.
[Pinned model card](https://github.com/openvinotoolkit/open_model_zoo/blob/1b8ed573991e915937610b99dcc6cdfa4f68de6a/models/public/anti-spoof-mn3/README.md).

The original training repository reports materially different results across
datasets, a reason to test on held-out cameras and attack media rather than
tune only to this laptop. [Training and evaluation repository](https://github.com/kprokofi/light-weight-face-anti-spoofing).

MiniFASNet is a smaller candidate (roughly 0.4 million parameters), but its
export and multi-crop preprocessing need separate verification. Its authors
also warn about camera and scene differences. It is not integrated here.
[Silent-Face-Anti-Spoofing](https://github.com/minivision-ai/Silent-Face-Anti-Spoofing/blob/master/README_EN.md).

Artifact provenance:

- Source: [Open Model Zoo 2022.1 ONNX artifact](https://storage.openvinotoolkit.org/repositories/open_model_zoo/public/2022.1/anti-spoof-mn3/anti-spoof-mn3.onnx).
- Manifest revision: `1b8ed573991e915937610b99dcc6cdfa4f68de6a`.
- Size: 12,270,179 bytes.
- Upstream SHA-384: `6de4534964b723397b3e8c995cadcf43bc007cc2f9930b95ae25f76adccece5d1d4d058d0b15117b9e4a9f758424f92a`.
- SHA-256 after upstream verification: `c4c99af04603b62d7e44f6f4daeb33e0daeccc696008c0b1d62f6f5cebbb3262`.

The loader checks size and SHA-256 before parsing those same bytes as ONNX.
Missing, modified, or unsupported models cannot fall back to identity-only auth.
The provisional classifier thresholds are live ≥0.99 and spoof ≥0.90; other
valid outputs are uncertain, invalid outputs are unavailable. These scores are
not calibrated probabilities of a safe unlock.

The model card and original repository state MIT. The pinned
[download manifest](https://github.com/openvinotoolkit/open_model_zoo/blob/1b8ed573991e915937610b99dcc6cdfa4f68de6a/models/public/anti-spoof-mn3/model.yml)
instead links a fork's Apache-2.0 license. Resolve the weights' licensing and
notice requirements before redistribution. Weights are ignored by Git, are not
bundled in packages, and are not downloaded by normal setup.

## Lighting, glasses, hair, and skin

The recognition model already uses aligned face embeddings, not a hairstyle
or beard classifier. Enrollment builds five pose centroids; it does not train
or fine-tune a network. That design does not guarantee recognition under new
eyewear, facial hair, makeup, aging, or lighting. These need measured testing.
[OpenCV's alignment and recognition interface](https://docs.opencv.org/4.x/d0/dd4/tutorial_dnn_face.html).

A dense face mesh estimates geometry from an image; it is not a physical depth
measurement or proof of living skin. The same facial structure is visible in
a photograph. MediaPipe's mesh is explicitly a monocular landmark model, not a
reviewed authentication factor. [Model card](https://storage.googleapis.com/mediapipe-assets/Model%20Card%20MediaPipe%20Face%20Mesh%20V2.pdf).

Current changes reject severely clipped shadows/glare as well as existing
mean-exposure and blur failures, and provide light/glare guidance. Thresholds
need evaluation across skin tones and cameras: a quality rejection is a failed
user attempt, not a reason to exclude that person from results. No skin-color
identity rule, inferred pores, synthetic relighting, or adaptive lower matching
threshold is used. No screen flash or camera exposure control is implemented.

Planned robustness work: deliberately consented, password-authorized additional
enrollment conditions (including glasses on/off), held-out sessions on different
days, then evaluate profile aggregation and illumination changes against both
genuine users and impostors. This additional-condition enrollment is **not yet
implemented**. Do not learn from successful unlocks: accepting a spoof must not
change the stored identity. More templates also increase acceptance
opportunities, so they require fresh threshold calibration, not just a new UI.

## Safe evaluation commands

Build the development binaries and explicitly obtain the optional artifact:

```bash
./scripts/build-gui.sh
./scripts/download-presentation-model.sh --i-understand-experimental-model
./scripts/download-presentation-model.sh --check
./build-gui/daemon/face-unlock-presentation-evaluate \
  --model models/experimental/anti-spoof-mn3.onnx --synthetic-benchmark
```

The synthetic benchmark tests execution and latency, not accuracy. Local Intel
i5-12500H results are recorded in [the benchmark note](benchmarks/presentation-local.md).

With the camera owner present and consenting, the following makes a five-second,
no-save observation. It cannot authenticate, enroll, or write to PAM:

```bash
./build-gui/daemon/face-unlock-presentation-evaluate \
  --model models/experimental/anti-spoof-mn3.onnx \
  --detector-model models/face_detection_yunet.onnx \
  --label bona_fide --lighting indoor --appearance glasses \
  --i-consent-camera --seconds 5
```

Use the YuNet path selected for your OpenCV version. Labels `photo` and
`screen_replay` identify attack observations; they never change decisions.
Record normal, dim, backlit, and bright conditions, and usual appearance,
glasses/no-glasses, changed facial hair, and changed hairstyle. Keep enrollment
separate from evaluation. Log aggregate counts only; do not commit biometrics.
Frame counts are correlated observations, not independent trials or a measured
false-accept rate. Include inability to acquire a qualified face in the report.

Before reconsidering activation: test real subjects, printed photos and display
replays on held-out devices; measure whole-attempt attack acceptance and genuine
rejection with uncertainty estimates, latency, and camera closure; review
demographic/appearance failures, licensing, and the same-user trust boundary.
One local photo rejection, one successful live scan, or a fast benchmark does
not meet that bar. Keep password-only authentication until that review.
