# Experimental presentation classifier: local execution check

2026-12-28, Intel i5-12500H, Ubuntu 26.04.1, OpenCV 4.10, four OpenCV CPU
threads. No CUDA, camera, user image, or enrollment template was used.

Command:

```bash
./build-gui/daemon/face-unlock-presentation-evaluate \
  --model models/experimental/anti-spoof-mn3.onnx --synthetic-benchmark
```

The input is deterministic synthetic noise with a fixed crop. After three warmup
calls, two 30-call runs measured approximately 4–5 ms median and 5–8 ms p95. Timings
include cropping, normalization, inference, and output validation; they exclude
model load, camera startup, detection, identity matching, and PAM. Scheduling
and thermal state can change them. AMD performance remains unmeasured.

This establishes only that the pinned ONNX model executes on this CPU/OpenCV
combination. It establishes **nothing about genuine-user or spoof accuracy**.
Face authentication remains disabled on the development machine after the
reported photo acceptance. See the [evaluation protocol](../presentation-attack-defense.md).

## Consented live-face observation

A five-second no-save run on the same machine, labelled `bona_fide`, `indoor`,
`usual`, produced 26 classifier observations: 3 live and 23 uncertain. Inference
was 4.44 ms p50 / 5.81 ms p95, and camera release was confirmed. The evaluator
cannot authenticate and did not read an enrollment profile.

This is one short, correlated observation, not a genuine acceptance rate. It
exposes a usability concern at the provisional threshold; the threshold was not
lowered. The replacement classifier has not yet been tested against the photo
that unlocked beta.2. Activation remains on hold.
