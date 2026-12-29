#pragma once

#include <functional>
#include <mutex>
#include <string>

#include "camera_lease.h"
#include "detector.h"
#include "face_profile.h"
#include "frame_quality.h"
#include "recognizer.h"
#include "presentation_check.h"

namespace face_unlock {

struct AuthenticationPolicy {
  double cosine_threshold = 0.50;
  int maximum_candidates = 3;
  int required_matches = 2;
  int maximum_attempts = 3;
  int attempt_window_ms = 500;
  int total_timeout_ms = 2800;
  int capture_window_ms = 1600;
  int camera_release_timeout_ms = 700;
  int poll_interval_ms = 50;
};

struct AuthenticationResult {
  bool authenticated = false;
  bool camera_released = false;
  std::string reason = "not_started";
  int qualified_candidates = 0;
  int matched_candidates = 0;
  int attempts_used = 0;
  std::string last_scan_reason = "not_started";
  double best_similarity = -1.0;
  double total_ms = 0.0;
};

using FaceProfileLoader = std::function<FaceProfile()>;

class AuthenticationController final {
public:
  AuthenticationController(
    CameraLeaseManager* camera,
    FaceDetector* detector,
    FaceEmbedder* embedder,
    FaceProfileLoader profile_loader,
    AuthenticationPolicy policy = AuthenticationPolicy{},
    const FrameQualityPolicy& quality_policy = FrameQualityPolicy{},
    PresentationVerifier* presentation_verifier = nullptr,
    std::function<void(int, const std::string&)> progress = {}
  );

  AuthenticationResult authenticate();
  const AuthenticationPolicy& policy() const;

private:
  CameraLeaseManager* camera_ = nullptr;
  FaceDetector* detector_ = nullptr;
  FaceEmbedder* embedder_ = nullptr;
  FaceProfileLoader profile_loader_;
  AuthenticationPolicy policy_;
  FrameQualityPolicy quality_policy_;
  PresentationVerifier* presentation_verifier_;
  std::function<void(int, const std::string&)> progress_;
  std::mutex operation_mutex_;
};

}  // namespace face_unlock
