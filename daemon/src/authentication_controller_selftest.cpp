#include "authentication_controller.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {

struct CameraStats {
  std::atomic<int> opens{0};
  std::atomic<int> closes{0};
};

cv::Mat checker_frame() {
  cv::Mat frame(300, 320, CV_8UC3);
  for (int y = 0; y < frame.rows; ++y) {
    for (int x = 0; x < frame.cols; ++x) {
      const unsigned char value =
        ((x / 8 + y / 8) % 2 == 0) ? 60 : 180;
      frame.at<cv::Vec3b>(y, x) = cv::Vec3b(value, value, value);
    }
  }
  return frame;
}

class TestCameraSource final : public face_unlock::CameraSource {
public:
  explicit TestCameraSource(std::shared_ptr<CameraStats> stats)
      : stats_(std::move(stats)), frame_(checker_frame()) {}

  bool open(int camera_index) override {
    ++stats_->opens;
    return camera_index == 0;
  }

  bool read(cv::Mat& frame) override {
    frame_.copyTo(frame);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return true;
  }

  void close() override {
    ++stats_->closes;
  }

private:
  std::shared_ptr<CameraStats> stats_;
  cv::Mat frame_;
};

class TestDetector final : public face_unlock::FaceDetector {
public:
  bool missing = false;
  std::string backend_name() const override { return "test"; }

  face_unlock::DetectorResult detect(const cv::Mat&) override {
    if (missing) return face_unlock::DetectorResult{"test", {}};
    face_unlock::DetectionBox box;
    box.x = 80;
    box.y = 60;
    box.w = 160;
    box.h = 180;
    box.score = 0.99;
    box.landmarks = {
      {120.0F, 120.0F}, {200.0F, 120.0F}, {160.0F, 155.0F},
      {130.0F, 195.0F}, {190.0F, 195.0F},
    };
    return face_unlock::DetectorResult{"test", {box}};
  }
};

class TestEmbedder final : public face_unlock::FaceEmbedder {
public:
  int calls = 0;
  std::vector<bool> match_sequence;
  explicit TestEmbedder(std::vector<float> values, int delay_ms = 0)
      : values_(std::move(values)), delay_ms_(delay_ms) {}

  std::string model_id() const override { return "test-model"; }

  face_unlock::FaceEmbedding align_and_embed(
    const cv::Mat&,
    const face_unlock::DetectionBox&
  ) override {
    ++calls;
    std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms_));
    if (!match_sequence.empty()) {
      const bool match = match_sequence[(calls - 1) % match_sequence.size()];
      return face_unlock::FaceEmbedding{"test-model", match ?
        std::vector<float>{1.0F, 0.0F} : std::vector<float>{0.0F, 1.0F}};
    }
    return face_unlock::FaceEmbedding{"test-model", values_};
  }

private:
  std::vector<float> values_;
  int delay_ms_;
};

class TestPresentation final : public face_unlock::PresentationVerifier {
public:
  face_unlock::PresentationVerdict verdict = face_unlock::PresentationVerdict::Live;
  face_unlock::PresentationResult evaluate(const cv::Mat&, const face_unlock::DetectionBox&) override {
    face_unlock::PresentationResult result;
    result.verdict = verdict;
    return result;
  }
};

face_unlock::FaceProfile test_profile() {
  face_unlock::FaceProfile profile;
  profile.model_id = "test-model";
  profile.embedding_dim = 2;
  for (int index = 0; index < 5; ++index) {
    face_unlock::PoseTemplate pose;
    pose.pose = static_cast<face_unlock::PoseSlot>(index);
    pose.sample_count = 3;
    pose.centroid = {1.0F, 0.0F};
    profile.poses.push_back(pose);
  }
  return profile;
}

face_unlock::CameraSourceFactory camera_factory(
  const std::shared_ptr<CameraStats>& stats
) {
  return [stats]() {
    return std::make_unique<TestCameraSource>(stats);
  };
}

face_unlock::CameraLeasePolicy camera_policy() {
  face_unlock::CameraLeasePolicy policy;
  policy.open_timeout_ms = 200;
  policy.first_frame_timeout_ms = 200;
  policy.active_duration_ms = 300;
  return policy;
}

face_unlock::AuthenticationPolicy auth_policy() {
  face_unlock::AuthenticationPolicy policy;
  policy.cosine_threshold = 0.50;
  policy.maximum_candidates = 3;
  policy.required_matches = 2;
  policy.total_timeout_ms = 500;
  policy.capture_window_ms = 300;
  policy.camera_release_timeout_ms = 300;
  policy.poll_interval_ms = 1;
  policy.attempt_window_ms = 40;
  return policy;
}

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

}  // namespace

int main() {
  try {
    TestDetector detector;
    TestPresentation presentation;

    auto success_stats = std::make_shared<CameraStats>();
    face_unlock::CameraLeaseManager success_camera(
      0,
      camera_policy(),
      camera_factory(success_stats)
    );
    TestEmbedder matching_embedder({1.0F, 0.0F});
    face_unlock::AuthenticationController success_controller(
      &success_camera,
      &detector,
      &matching_embedder,
      []() { return test_profile(); },
      auth_policy(), {}, &presentation
    );
    const auto success = success_controller.authenticate();
    require(success.authenticated && success.reason == "matched",
            "matching profile did not authenticate");
    require(success.qualified_candidates == 2 &&
            success.matched_candidates == 2,
            "multi-frame agreement was not enforced");
    require(success.camera_released && success_stats->closes == 1,
            "camera was not closed before authentication success");

    auto failure_stats = std::make_shared<CameraStats>();
    face_unlock::CameraLeaseManager failure_camera(
      0,
      camera_policy(),
      camera_factory(failure_stats)
    );
    TestEmbedder different_embedder({0.0F, 1.0F});
    face_unlock::AuthenticationController failure_controller(
      &failure_camera,
      &detector,
      &different_embedder,
      []() { return test_profile(); },
      auth_policy(), {}, &presentation
    );
    const auto failure = failure_controller.authenticate();
    require(!failure.authenticated &&
            failure.reason == "attempt_limit_reached" &&
            failure.qualified_candidates == 9 && failure.attempts_used == 3,
            "three independent scan attempts were not enforced");
    require(failure.camera_released && failure_stats->closes == 1,
            "camera was not closed after authentication failure");

    different_embedder.calls = 0;
    different_embedder.match_sequence = {true, false, false};
    const auto scattered = failure_controller.authenticate();
    require(!scattered.authenticated && scattered.attempts_used == 3 &&
            scattered.matched_candidates == 3 && scattered.camera_released,
            "partial matches from separate attempts were pooled");
    different_embedder.calls = 0;
    different_embedder.match_sequence = {false, false, false, false, false, false, true, true};
    const auto recovered = failure_controller.authenticate();
    require(recovered.authenticated && recovered.attempts_used == 3 &&
            recovered.qualified_candidates == 8 && recovered.camera_released,
            "third scan could not recover with two independent matching frames");

    detector.missing = true;
    const int before_missing = different_embedder.calls;
    const auto no_face = failure_controller.authenticate();
    require(!no_face.authenticated && no_face.attempts_used == 3 &&
            no_face.camera_released && different_embedder.calls == before_missing,
            "quality-only failures did not exhaust the bounded scan budget");
    detector.missing = false;

    auto slow_stats = std::make_shared<CameraStats>();
    face_unlock::CameraLeaseManager slow_camera(
      0, camera_policy(), camera_factory(slow_stats)
    );
    TestEmbedder slow_embedder({1.0F, 0.0F}, 550);
    auto slow_policy = auth_policy();
    slow_policy.required_matches = 1;
    face_unlock::AuthenticationController slow_controller(
      &slow_camera, &detector, &slow_embedder,
      []() { return test_profile(); }, slow_policy, {}, &presentation
    );
    const auto slow = slow_controller.authenticate();
    require(!slow.authenticated && slow.reason == "authentication_timeout" &&
            slow.camera_released && slow_stats->closes == 1,
            "overdue inference authenticated or left the camera open");

    TestEmbedder ended_embedder({1.0F, 0.0F}, 180);
    auto ended_policy = auth_policy();
    ended_policy.required_matches = 1;
    ended_policy.capture_window_ms = 100;
    face_unlock::AuthenticationController ended_controller(
      &slow_camera, &detector, &ended_embedder,
      []() { return test_profile(); }, ended_policy, {}, &presentation
    );
    const auto ended = ended_controller.authenticate();
    require(!ended.authenticated && ended.reason == "camera_lease_ended" &&
            ended.camera_released,
            "inference authenticated after its camera lease ended");

    auto load_stats = std::make_shared<CameraStats>();
    face_unlock::CameraLeaseManager load_camera(
      0,
      camera_policy(),
      camera_factory(load_stats)
    );
    face_unlock::AuthenticationController load_failure_controller(
      &load_camera,
      &detector,
      &matching_embedder,
      []() -> face_unlock::FaceProfile {
        throw std::runtime_error("injected profile failure");
      },
      auth_policy(), {}, &presentation
    );
    const auto load_failure = load_failure_controller.authenticate();
    require(!load_failure.authenticated &&
            load_failure.reason == "profile_load_failed" &&
            load_stats->opens == 0,
            "profile failure opened the camera or did not fail closed");

    bool invalid_policy_rejected = false;
    try {
      auto invalid = auth_policy();
      invalid.cosine_threshold = 0.2;
      face_unlock::AuthenticationController invalid_controller(
        &load_camera,
        &detector,
        &matching_embedder,
        []() { return test_profile(); },
        invalid, {}, &presentation
      );
      (void)invalid_controller;
    } catch (const std::runtime_error&) {
      invalid_policy_rejected = true;
    }
    require(invalid_policy_rejected, "unsafe authentication threshold accepted");
    invalid_policy_rejected = false;
    try {
      auto invalid = auth_policy();
      invalid.maximum_attempts = 4;
      face_unlock::AuthenticationController controller(&load_camera, &detector,
        &matching_embedder, []() { return test_profile(); }, invalid, {}, &presentation);
    } catch (const std::runtime_error&) { invalid_policy_rejected = true; }
    require(invalid_policy_rejected, "more than three scan attempts were allowed");

    face_unlock::AuthenticationController no_presentation(
      &load_camera, &detector, &matching_embedder, []() { return test_profile(); }, auth_policy());
    require(no_presentation.authenticate().reason == "presentation_check_unavailable" &&
            load_stats->opens == 0, "missing presentation check did not fail before camera access");
    for (const auto verdict : {face_unlock::PresentationVerdict::Spoof,
                              face_unlock::PresentationVerdict::Unavailable,
                              face_unlock::PresentationVerdict::Uncertain}) {
      presentation.verdict = verdict;
      const int before = matching_embedder.calls;
      const auto rejected = success_controller.authenticate();
      require(!rejected.authenticated && rejected.camera_released &&
              matching_embedder.calls == before, "presentation failure reached identity matching");
      if (verdict == face_unlock::PresentationVerdict::Uncertain)
        require(rejected.attempts_used == 3, "uncertain frames did not exhaust three scan windows");
      else require(rejected.attempts_used == 1, "spoof/error must immediately require password");
    }

    std::cout << "authentication_three_scan_attempts_status: ok\n";
    std::cout << "authentication_presentation_gate_status: ok\n";
    std::cout << "authentication_multi_frame_status: ok\n";
    std::cout << "authentication_camera_release_status: ok\n";
    std::cout << "authentication_profile_failure_status: ok\n";
    std::cout << "authentication_threshold_guard_status: ok\n";
    std::cout << "status: ok\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "status: failed\nerror: " << error.what() << '\n';
    return 1;
  }
}
