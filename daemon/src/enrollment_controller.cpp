#include "enrollment_controller.h"

#include <cmath>
#include <chrono>
#include <stdexcept>
#include <utility>
#include <algorithm>
#include <opencv2/imgproc.hpp>
#include <sodium.h>

namespace face_unlock {
namespace {

double elapsed_ms(
  const std::chrono::steady_clock::time_point& start,
  const std::chrono::steady_clock::time_point& end
) {
  return static_cast<double>(
    std::chrono::duration_cast<std::chrono::microseconds>(end - start).count()
  ) / 1000.0;
}

}  // namespace

EnrollmentController::EnrollmentController(
  CameraLeaseManager* camera,
  FaceDetector* detector,
  FaceEmbedder* embedder,
  ProfileStoragePaths storage_paths,
  EnrollmentPolicy policy,
  int camera_lease_ms
) :
    camera_(camera),
    detector_(detector),
    embedder_(embedder),
    storage_paths_(std::move(storage_paths)),
    session_(policy),
    camera_lease_ms_(camera_lease_ms) {
  if (camera_lease_ms_ < 1000 || camera_lease_ms_ > 300000) {
    throw std::runtime_error("invalid enrollment camera lease");
  }
}

EnrollmentOperationResult EnrollmentController::result(
  bool ok,
  const std::string& reason
) const {
  EnrollmentOperationResult value;
  value.ok = ok;
  value.reason = reason;
  value.enrollment = session_.status();
  const auto camera = camera_ != nullptr ? camera_->status() : CameraLeaseStatus{};
  value.camera_released = !camera.camera_open &&
    (camera.state == CameraLeaseState::Idle || camera.state == CameraLeaseState::Failed);
  return value;
}

EnrollmentOperationResult EnrollmentController::start() {
  const EnrollmentStatus current = session_.status();
  if (current.state == EnrollmentState::Collecting ||
      current.state == EnrollmentState::Validating ||
      current.state == EnrollmentState::Ready) {
    return result(false, "enrollment_already_active");
  }
  if (camera_ == nullptr) {
    return result(false, "camera_manager_unavailable");
  }
  if (detector_ == nullptr || detector_->backend_name() != "yunet") {
    return result(false, "landmark_detector_required");
  }
  if (embedder_ == nullptr || embedder_->model_id().empty()) {
    return result(false, "recognizer_unavailable");
  }
  const CameraLeaseState camera_state = camera_->status().state;
  if (camera_state == CameraLeaseState::Opening ||
      camera_state == CameraLeaseState::Active ||
      camera_state == CameraLeaseState::Stopping) {
    return result(false, "camera_busy");
  }

  try {
    session_.start(embedder_->model_id());
    last_processed_frames_total_ = 0;
    center_pitch_sum_ = 0.0;
    center_pitch_samples_ = 0;
  } catch (const std::exception&) {
    return result(false, "enrollment_session_start_failed");
  }

  const CameraLeaseStartResult camera_start =
    camera_->start(camera_lease_ms_);
  if (!camera_start.accepted) {
    session_.cancel();
    return result(false, camera_start.reason);
  }
  return result(true, "started");
}

EnrollmentOperationResult EnrollmentController::capture(bool include_preview) {
  const EnrollmentState session_state = session_.status().state;
  if (session_state != EnrollmentState::Collecting &&
      session_state != EnrollmentState::Validating) {
    return result(false, "enrollment_not_collecting");
  }
  if (camera_ == nullptr || detector_ == nullptr || embedder_ == nullptr) {
    return result(false, "enrollment_runtime_unavailable");
  }

  (void)camera_->renew(camera_lease_ms_);

  cv::Mat frame;
  unsigned long long frames_total = 0;
  if (!camera_->snapshot(
        frame,
        frames_total,
        last_processed_frames_total_
      )) {
    EnrollmentOperationResult current = status();
    if (!current.ok) return current;
    const CameraLeaseStatus camera_status = camera_->status();
    return result(
      false,
      camera_status.frame_available ?
        "camera_frame_unchanged" : "camera_not_ready"
    );
  }
  last_processed_frames_total_ = frames_total;

  DetectorResult detections;
  const auto detector_started = std::chrono::steady_clock::now();
  try {
    detections = detector_->detect(frame);
  } catch (const std::exception&) {
    return result(false, "detector_inference_failed");
  }
  const auto detector_finished = std::chrono::steady_clock::now();

  EnrollmentOperationResult value;
  if (include_preview && frame.type() == CV_8UC3) {
    // Preview must not open a second camera or change the inference input.
    // Raw RGB avoids introducing an image-codec parser into this local protocol.
    try {
      const double scale = std::min({1.0, 160.0 / frame.cols, 120.0 / frame.rows});
      cv::Mat small, rgb;
      cv::resize(frame, small, cv::Size(std::max(1, static_cast<int>(frame.cols * scale)),
        std::max(1, static_cast<int>(frame.rows * scale))), 0, 0, cv::INTER_AREA);
      cv::cvtColor(small, rgb, cv::COLOR_BGR2RGB);
      const size_t size = rgb.total() * rgb.elemSize();
      std::string encoded(sodium_base64_ENCODED_LEN(size, sodium_base64_VARIANT_ORIGINAL), '\0');
      sodium_bin2base64(encoded.data(), encoded.size(), rgb.data, size, sodium_base64_VARIANT_ORIGINAL);
      encoded.resize(encoded.size() - 1);
      value.preview_width = rgb.cols;
      value.preview_height = rgb.rows;
      value.preview_rgb_base64 = std::move(encoded);
    } catch (const std::exception&) {
      // Preview failure does not relax enrollment quality or validation.
    }
  }
  value.faces_detected = detections.boxes.size();
  value.detector_ms = elapsed_ms(detector_started, detector_finished);
  try {
    value.quality = evaluate_frame_quality(frame, detections);
  } catch (const std::exception&) {
    value.reason = "quality_evaluation_failed";
    value.enrollment = session_.status();
    return value;
  }
  if (!value.quality.approved) {
    value.reason = value.quality.reason;
    value.enrollment = session_.status();
    return value;
  }

  PoseEstimate pose = estimate_pose(detections.boxes.front());
  const bool center_baseline_available = center_pitch_samples_ > 0;
  const double center_pitch = center_baseline_available ?
    center_pitch_sum_ / static_cast<double>(center_pitch_samples_) :
    pose.pitch;
  if (pose.valid && center_baseline_available &&
      std::abs(pose.yaw) < 0.16) {
    const double pitch_delta = pose.pitch - center_pitch;
    if (pitch_delta <= -0.035) {
      pose.pose = PoseSlot::Up;
    } else if (pitch_delta >= 0.035) {
      pose.pose = PoseSlot::Down;
    } else {
      pose.pose = PoseSlot::Center;
    }
  }
  value.pose = pose.pose;
  value.pose_yaw = pose.yaw;
  value.pose_pitch = pose.pitch;
  value.pose_pitch_baseline = center_pitch;
  value.pose_pitch_delta = pose.pitch - center_pitch;
  if (!pose.valid || value.pose == PoseSlot::Unknown) {
    value.reason = "pose_unknown";
    value.enrollment = session_.status();
    return value;
  }

  FaceEmbedding embedding;
  const auto embedding_started = std::chrono::steady_clock::now();
  try {
    embedding = embedder_->align_and_embed(
      frame,
      detections.boxes.front()
    );
  } catch (const std::exception&) {
    value.reason = "embedding_inference_failed";
    value.enrollment = session_.status();
    return value;
  }
  const auto embedding_finished = std::chrono::steady_clock::now();
  value.embedding_ms = elapsed_ms(embedding_started, embedding_finished);

  const AddSampleResult added = session_.add_sample(
    embedding,
    value.pose,
    1.0
  );
  value.ok = added.accepted;
  value.sample_accepted = added.accepted;
  value.reason = added.reason;
  value.enrollment = session_.status();
  if (session_state == EnrollmentState::Collecting && added.accepted &&
      value.pose == PoseSlot::Center) {
    center_pitch_sum_ += pose.pitch;
    ++center_pitch_samples_;
  }
  if (value.enrollment.state == EnrollmentState::Ready) {
    value.preview_rgb_base64.clear();
    value.preview_width = value.preview_height = 0;
    value.camera_released = camera_->stop("enrollment_ready").released;
    if (!value.camera_released) {
      value.ok = false;
      value.reason = "camera_release_not_confirmed";
    }
  }
  return value;
}

EnrollmentOperationResult EnrollmentController::status() {
  const EnrollmentState session_state = session_.status().state;
  if ((session_state == EnrollmentState::Collecting ||
       session_state == EnrollmentState::Validating) &&
      camera_ != nullptr) {
    const CameraLeaseStatus camera_status = camera_->status();
    if (camera_status.state == CameraLeaseState::Failed) {
      session_.cancel();
      return result(false, "enrollment_camera_failed");
    }
    if (camera_status.state == CameraLeaseState::Idle &&
        camera_status.release_reason != "never_started" &&
        camera_status.release_reason != "start_requested") {
      session_.cancel();
      return result(false, "enrollment_camera_lease_ended");
    }
  }
  return result(true, session_.status().last_reason);
}

EnrollmentOperationResult EnrollmentController::cancel() {
  const EnrollmentStatus cancelled = session_.cancel();
  bool released = true;
  if (camera_ != nullptr) {
    released = camera_->stop("enrollment_cancelled").released;
  }
  center_pitch_sum_ = 0.0;
  center_pitch_samples_ = 0;
  EnrollmentOperationResult value = result(released,
    released ? "cancelled" : "camera_release_not_confirmed");
  value.camera_released = released;
  value.enrollment = cancelled;
  return value;
}

EnrollmentOperationResult EnrollmentController::commit() {
  if (session_.status().state != EnrollmentState::Ready) {
    return result(false, "enrollment_not_ready");
  }

  if (camera_ != nullptr && !camera_->stop("enrollment_commit").released) {
    return result(false, "camera_release_not_confirmed");
  }

  FaceProfile profile;
  try {
    profile = session_.finalize();
  } catch (const std::exception&) {
    return result(false, "profile_finalize_failed");
  }

  const EnrollmentStatus validation = session_.status();
  const ProfileStorageMetadata metadata{
    validation.validation_progress_percent == 100,
    validation.validation_samples,
    validation.lowest_validation_similarity,
    validation.minimum_validation_similarity,
  };
  const ProfileStorageResult stored = commit_encrypted_face_profile(
    profile,
    storage_paths_,
    metadata
  );
  if (!stored.ok) {
    return result(false, stored.reason);
  }

  EnrollmentOperationResult value = result(true, "committed");
  value.key_created = stored.key_created;
  value.enrollment = session_.mark_committed();
  if (camera_ != nullptr) {
    (void)camera_->stop("enrollment_committed");
  }
  return value;
}

}  // namespace face_unlock
