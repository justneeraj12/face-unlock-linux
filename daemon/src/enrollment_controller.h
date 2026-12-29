#pragma once

#include <cstddef>
#include <string>

#include "camera_lease.h"
#include "detector.h"
#include "enrollment_session.h"
#include "frame_quality.h"
#include "profile_storage.h"
#include "recognizer.h"

namespace face_unlock {

struct EnrollmentOperationResult {
  bool ok = false;
  bool sample_accepted = false;
  bool key_created = false;
  bool camera_released = false;
  std::string reason = "not_started";
  EnrollmentStatus enrollment;
  PoseSlot pose = PoseSlot::Unknown;
  double pose_yaw = 0.0;
  double pose_pitch = 0.0;
  double pose_pitch_baseline = 0.0;
  double pose_pitch_delta = 0.0;
  std::size_t faces_detected = 0;
  double detector_ms = 0.0;
  double embedding_ms = 0.0;
  FrameQualityResult quality;
  // Optional, bounded, in-memory preview for the enrollment UI only.
  std::string preview_rgb_base64;
  int preview_width = 0;
  int preview_height = 0;
};

class EnrollmentController final {
public:
  EnrollmentController(
    CameraLeaseManager* camera,
    FaceDetector* detector,
    FaceEmbedder* embedder,
    ProfileStoragePaths storage_paths,
    EnrollmentPolicy policy = EnrollmentPolicy{},
    int camera_lease_ms = 10000
  );

  EnrollmentOperationResult start();
  EnrollmentOperationResult capture(bool include_preview = false);
  EnrollmentOperationResult status();
  EnrollmentOperationResult cancel();
  EnrollmentOperationResult commit();

private:
  EnrollmentOperationResult result(
    bool ok,
    const std::string& reason
  ) const;

  CameraLeaseManager* camera_ = nullptr;
  FaceDetector* detector_ = nullptr;
  FaceEmbedder* embedder_ = nullptr;
  ProfileStoragePaths storage_paths_;
  EnrollmentSession session_;
  unsigned long long last_processed_frames_total_ = 0;
  int camera_lease_ms_ = 10000;
  double center_pitch_sum_ = 0.0;
  std::size_t center_pitch_samples_ = 0;
};

}  // namespace face_unlock
