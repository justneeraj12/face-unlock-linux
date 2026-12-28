# Beta 2 local component measurements

Date: 2026-12-28. Host: Intel i5-12500H development laptop, Ubuntu 26.04.1,
OpenCV 4.10. CPU inference; synthetic 112×112 input, no camera or biometric
data. These numbers do not establish recognition accuracy or unlock latency.

SFace: five warm-up runs, 100 measured iterations per thread setting:

| OpenCV threads | p50 ms | p95 ms |
|---:|---:|---:|
| 1 | 20.299 | 20.648 |
| 2 | 12.804 | 15.500 |
| 4 | 8.451 | 12.953 |
| 12 (OpenCV default on this host) | 7.334 | 8.156 |

The daemon uses four threads by default as a CPU-budget tradeoff. Set
`cpu_threads` to 1–8 in configuration for local measurements; the daemon also
caps the request to the available CPU count. Models warm once on synthetic
input at startup before requests are accepted.

Reproduce a recognizer run:

```bash
./build-gui/daemon/face-unlock-recognizer-selftest \
  --sface-model models/face_recognition_sface_2021dec.onnx \
  --warmup 5 --iterations 100 --threads 4
```

Scanner: 300 raster frames at 960×540 took 623.141 ms, mean 2.077 ms/frame.
At the active 20 FPS cap this is approximately 42 ms of rendering time per
second on this host, excluding compositor overhead. Hidden/idle states stop
the timer. This is not a zero-resource animation or a device-independent claim.

```bash
QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME= QT_STYLE_OVERRIDE=Fusion \
  ./build-gui/gui/face-unlock-enroll --benchmark-scanner 300
```

Camera startup and exposure remain separate from inference. Use the camera
lease and native-verification benchmarks for those stages; a score benchmark
is not an end-to-end unlock test.

One live camera-lease run on the built-in HD Webcam opened in 234 ms and
delivered the first 640×480 frame 1100 ms after the lease worker started.
Cancellation reported `released:true` and `camera_open:false`. No frame was
persisted. No enrolled profile was present, so this run did not test identity
matching or lock-screen unlock.
