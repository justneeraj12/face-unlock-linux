#include "authentication_controller.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "verification_pipeline.h"

namespace face_unlock {
namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(
  const Clock::time_point& start,
  const Clock::time_point& finish
) {
  return static_cast<double>(
    std::chrono::duration_cast<std::chrono::microseconds>(finish - start).count()
  ) / 1000.0;
}

void validate_policy(const AuthenticationPolicy& policy) {
  if (!std::isfinite(policy.cosine_threshold) ||
      policy.cosine_threshold < 0.363 ||
      policy.cosine_threshold > 0.95 ||
      policy.maximum_candidates < 1 ||
      policy.maximum_candidates > 10 ||
      policy.required_matches < 1 ||
      policy.required_matches > policy.maximum_candidates ||
      policy.maximum_attempts < 1 || policy.maximum_attempts > 3 ||
      policy.attempt_window_ms < 20 || policy.attempt_window_ms > 1000 ||
      policy.total_timeout_ms < 500 ||
      policy.total_timeout_ms > 5000 ||
      policy.capture_window_ms < 100 ||
      policy.capture_window_ms > policy.total_timeout_ms ||
      policy.camera_release_timeout_ms < 0 ||
      policy.camera_release_timeout_ms > 2000 ||
      policy.poll_interval_ms < 1 ||
      policy.poll_interval_ms > 100) {
    throw std::runtime_error("invalid authentication policy");
  }
}

}  // namespace

AuthenticationController::AuthenticationController(
  CameraLeaseManager* camera,
  FaceDetector* detector,
  FaceEmbedder* embedder,
  FaceProfileLoader profile_loader,
  AuthenticationPolicy policy,
  const FrameQualityPolicy& quality_policy,
  PresentationVerifier* presentation_verifier,
  std::function<void(int, const std::string&)> progress
) :
    camera_(camera),
    detector_(detector),
    embedder_(embedder),
    profile_loader_(std::move(profile_loader)),
    policy_(policy),
    quality_policy_(quality_policy),
    presentation_verifier_(presentation_verifier),
    progress_(std::move(progress)) {
  validate_policy(policy_);
  if (!profile_loader_) {
    throw std::runtime_error("face profile loader is required");
  }
}

AuthenticationResult AuthenticationController::authenticate() {
  std::lock_guard<std::mutex> operation_lock(operation_mutex_);
  AuthenticationResult result;
  const auto started = Clock::now();

  auto finish = [&](const std::string& reason, bool authenticated) {
    result.reason = reason;
    result.authenticated = authenticated;
    result.total_ms = elapsed_ms(started, Clock::now());
    return result;
  };

  if (camera_ == nullptr) {
    return finish("camera_manager_unavailable", false);
  }
  if (detector_ == nullptr) {
    return finish("detector_unavailable", false);
  }
  if (embedder_ == nullptr) {
    return finish("recognizer_unavailable", false);
  }
  if (presentation_verifier_ == nullptr) {
    return finish("presentation_check_unavailable", false);
  }

  FaceProfile profile;
  try {
    profile = profile_loader_();
    validate_face_profile(profile);
  } catch (const std::exception&) {
    return finish("profile_load_failed", false);
  }
  if (profile.model_id != embedder_->model_id()) {
    return finish("profile_model_mismatch", false);
  }
  if (elapsed_ms(started, Clock::now()) >= policy_.total_timeout_ms) {
    return finish("authentication_timeout", false);
  }

  DiagnosticVerificationPipeline pipeline(
    *detector_,
    [this](const cv::Mat& frame, const DetectionBox& detection) {
      return embedder_->align_and_embed(frame, detection);
    },
    profile,
    quality_policy_,
    presentation_verifier_
  );

  const CameraLeaseStartResult lease = camera_->start(
    policy_.capture_window_ms
  );
  if (!lease.accepted) {
    return finish(lease.reason.empty() ? "camera_start_failed" : lease.reason, false);
  }
  if (lease.already_active) {
    return finish("camera_busy", false);
  }

  bool lease_owned = true;
  auto close_camera = [&](const std::string& reason) {
    if (!lease_owned) return result.camera_released;
    const CameraLeaseStopResult stopped = camera_->stop(
      reason,
      policy_.camera_release_timeout_ms
    );
    result.camera_released = stopped.released;
    lease_owned = false;
    return result.camera_released;
  };

  unsigned long long last_frame_number = 0;
  std::string last_rejection = "no_qualified_frame";
  int attempt_candidates = 0;
  int attempt_matches = 0;
  auto attempt_started = Clock::now();
  bool first_frame_seen = false;
  result.attempts_used = 1;
  std::string displayed_reason;
  auto progress = [&](const std::string& reason) {
    result.last_scan_reason = reason;
    if (reason == displayed_reason) return;
    displayed_reason = reason;
    // Status is informational, not an authentication input.
    try { if (progress_) progress_(result.attempts_used, reason); } catch (...) {}
  };
  progress("scanning");
  auto next_attempt = [&]() {
    if (result.attempts_used >= policy_.maximum_attempts) return false;
    ++result.attempts_used;
    attempt_candidates = 0;
    attempt_matches = 0;
    attempt_started = Clock::now();
    displayed_reason.clear();
    progress("scanning");
    return true;
  };

  while (elapsed_ms(started, Clock::now()) < policy_.total_timeout_ms) {
    const CameraLeaseStatus camera_status = camera_->status();
    if (camera_status.generation != lease.generation) {
      close_camera("authentication_generation_changed");
      return finish("camera_generation_changed", false);
    }
    if (camera_status.state == CameraLeaseState::Failed) {
      close_camera("authentication_camera_failed");
      return finish(camera_status.release_reason, false);
    }
    if (camera_status.state == CameraLeaseState::Idle ||
        camera_status.state == CameraLeaseState::Stopping) {
      close_camera("authentication_camera_lease_ended");
      return finish(last_rejection, false);
    }
    if (first_frame_seen && elapsed_ms(attempt_started, Clock::now()) >= policy_.attempt_window_ms) {
      if (!next_attempt()) {
        close_camera("authentication_attempt_limit");
        return finish(result.camera_released ? "attempt_limit_reached" : "camera_release_timeout", false);
      }
    }

    cv::Mat frame;
    unsigned long long frame_number = 0;
    if (!camera_->wait_for_snapshot(
          frame,
          frame_number,
          last_frame_number,
          policy_.poll_interval_ms
        )) {
      continue;
    }
    last_frame_number = frame_number;
    if (!first_frame_seen) {
      first_frame_seen = true;
      attempt_started = Clock::now();
    }

    const DiagnosticVerificationResult candidate = pipeline.evaluate(frame);
    // Inference cannot be interrupted, but an overdue result must never unlock.
    if (elapsed_ms(started, Clock::now()) >= policy_.total_timeout_ms) {
      last_rejection = "authentication_timeout";
      break;
    }
    const CameraLeaseStatus evaluated_status = camera_->status();
    if (evaluated_status.generation != lease.generation ||
        evaluated_status.state != CameraLeaseState::Active) {
      close_camera("authentication_camera_lease_ended");
      return finish("camera_lease_ended", false);
    }
    if (!candidate.score_available) {
      last_rejection = candidate.reason;
      progress(last_rejection);
      // A rejected/failed presentation check is never retried as plain identity
      // matching. Uncertain observations may use the remaining bounded window.
      if (candidate.reason == "presentation_rejected" ||
          candidate.reason == "presentation_check_error" || candidate.reason == "pipeline_error") {
        close_camera("authentication_presentation_failed");
        return finish(candidate.reason, false);
      }
      continue;
    }

    // A frame that finished after its scan window cannot contribute to a later
    // attempt. Inference is synchronous, so check the deadline again afterward.
    if (elapsed_ms(attempt_started, Clock::now()) >= policy_.attempt_window_ms) continue;

    ++result.qualified_candidates;
    ++attempt_candidates;
    result.best_similarity = std::max(
      result.best_similarity,
      candidate.match.similarity
    );
    if (candidate.match.similarity >= policy_.cosine_threshold) {
      ++result.matched_candidates;
      ++attempt_matches;
    }

    if (attempt_matches >= policy_.required_matches) {
      if (!close_camera("authentication_succeeded")) {
        return finish("camera_release_timeout", false);
      }
      if (elapsed_ms(started, Clock::now()) >= policy_.total_timeout_ms) {
        return finish("authentication_timeout", false);
      }
      return finish("matched", true);
    }
    last_rejection = "identity_not_matched";
    progress(last_rejection);
    if (attempt_candidates >= policy_.maximum_candidates && !next_attempt()) {
      close_camera("authentication_attempt_limit");
      return finish(result.camera_released ? "attempt_limit_reached" : "camera_release_timeout", false);
    }
  }

  close_camera("authentication_timeout");
  if (!result.camera_released) {
    return finish("camera_release_timeout", false);
  }
  return finish("authentication_timeout", false);
}

const AuthenticationPolicy& AuthenticationController::policy() const {
  return policy_;
}

}  // namespace face_unlock
