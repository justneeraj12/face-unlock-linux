# Candidate Models

This document tracks the selected CPU baseline and possible future models.

Do not commit model artifacts until licensing and redistribution are reviewed.

## Current status

Current implemented model support:

- OpenCV YuNet CPU detection with five landmarks
- OpenCV SFace CPU alignment and normalized embeddings
- pinned, checksum-verified model downloads selected for the local OpenCV ABI
- C++ and Python enrollment, scoring, and benchmark paths
- TorchScript export stub
- optional LibTorch loader scaffold

## Selection rules

A model candidate must document:

- source
- license
- redistribution rights
- input shape
- preprocessing
- output shape
- export path
- expected latency
- threshold calibration method
- known limitations

## Detector candidates

| Candidate | Type | Pros | Concerns | Status |
|---|---|---|---|---|
| OpenCV Haar cascade | classical detector | already available, simple baseline | weak accuracy, poor robustness | baseline only |
| OpenCV YuNet | lightweight face detector | OpenCV ecosystem, modern lightweight detector | complete redistribution review before bundling weights | selected CPU baseline |
| MTCNN | detector + landmarks | common, good prototype option | multiple implementations/licenses, slower | candidate |
| RetinaFace | detector + landmarks | strong detection quality | model size, license/export complexity | candidate |
| SCRFD-style detector | lightweight modern detector | good speed/accuracy tradeoff | source/license selection needed | candidate |
| MediaPipe Face Detection | lightweight detector | good real-time behavior | integration/export path differs | candidate |

## Alignment candidates

| Candidate | Pros | Concerns | Status |
|---|---|---|---|
| detector-provided landmarks | simple pipeline | depends on detector quality | preferred if available |
| 5-point landmark model | standard face alignment | extra model dependency | candidate |
| no alignment baseline | simple | weaker recognition accuracy | baseline only |

## Embedding candidates

| Candidate | Pros | Concerns | Status |
|---|---|---|---|
| MobileFaceNet-style model | lightweight, laptop-friendly | need licensed pretrained weights | candidate |
| ArcFace ResNet-style model | strong recognition quality | larger, GPU preferred | candidate |
| FaceNet-style model | common conceptually | many old/unclear implementations | candidate |
| OpenCV SFace | compact ONNX embedding model | integrated OpenCV alignment and CPU inference | threshold and redistribution review still required | selected CPU baseline |
| lightweight ONNX face embedding model | export-friendly | license/source varies | future candidate |
| project EmbeddingStub | already implemented | random, not real recognition | test only |

## Implemented baseline path

Recommended first real prototype direction:

1. Select the compatible pinned YuNet revision for the installed OpenCV ABI.
2. Detect one face and five landmarks with YuNet on CPU.
3. Align and embed with SFace on CPU.
4. Build five pose centroids and validate them with held-out samples.
5. Require bounded multi-frame agreement during authentication.

## License review checklist

Before using a model:

- [ ] source URL recorded
- [ ] license recorded
- [ ] redistribution allowed
- [ ] commercial restrictions understood
- [ ] citation requirements documented
- [ ] model artifact not committed unless allowed
- [ ] export script documented

## Performance review checklist

For each candidate:

- [ ] CPU latency measured
- [ ] GPU latency measured if applicable
- [ ] model load time measured
- [ ] memory use noted
- [ ] detector success rate tested
- [ ] embedding output shape verified
- [ ] end-to-end prototype latency estimated

## Security review checklist

For each candidate:

- [ ] threshold calibration plan exists
- [ ] false accept risk considered
- [ ] false reject behavior considered
- [ ] spoof/liveness limitations documented
- [ ] password fallback remains available

## Current decision

YuNet plus SFace is the implemented development baseline because it is compact,
CPU-friendly, available through OpenCV, and works on Intel and AMD systems
without a vendor GPU runtime. Model artifacts remain downloaded separately;
they are not bundled until provenance and redistribution review is complete.

The remaining decision is not model wiring. It is whether measured local false
accept, false reject, pose, occlusion, thermal, and presentation-attack results
are strong enough to retain this baseline for a stable release.

## Proposing new candidates

Use the GitHub Model candidate issue template.

Required information:

- source URL
- license
- redistribution rights
- input/output details
- preprocessing requirements
- export path
- performance notes
- threshold calibration notes
- liveness/spoofing limitations
- privacy/security concerns

Do not attach private biometric data.
