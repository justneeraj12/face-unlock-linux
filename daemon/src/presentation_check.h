#pragma once

#include <string>
#include <opencv2/core.hpp>
#include <opencv2/dnn.hpp>
#include "detector.h"

namespace face_unlock {
enum class PresentationVerdict { Unavailable, Uncertain, Spoof, Live };
struct PresentationResult {
  PresentationVerdict verdict = PresentationVerdict::Unavailable;
  double live_probability = -1.0;
  double spoof_probability = -1.0;
  double elapsed_ms = 0.0;
};

class PresentationVerifier {
public:
  virtual ~PresentationVerifier() = default;
  virtual PresentationResult evaluate(const cv::Mat&, const DetectionBox&) = 0;
};

// Experimental classifier, not a claim of evaluated presentation-attack protection.
// Fixed upstream weights, OpenCV backend, CPU target only. Never retrains on enrollment.
class CpuPresentationVerifier final : public PresentationVerifier {
public:
  explicit CpuPresentationVerifier(const std::string& model_path);
  PresentationResult evaluate(const cv::Mat&, const DetectionBox&) override;
private:
  cv::dnn::Net network_;
};

cv::Mat presentation_input(const cv::Mat&, const DetectionBox&);
PresentationResult presentation_output(const cv::Mat&);
}  // namespace face_unlock
