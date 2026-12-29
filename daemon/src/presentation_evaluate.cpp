#include "camera_lease.h"
#include "frame_quality.h"
#include "presentation_check.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

int main(int argc, char** argv) {
  using namespace face_unlock;
  using Clock = std::chrono::steady_clock;
  try {
    std::string model, detector_model, label, lighting = "unspecified", appearance = "unspecified";
    bool synthetic = false, consent = false;
    int camera_index = 0, seconds = 5;
    for (int i = 1; i < argc; ++i) {
      const std::string option(argv[i]);
      if (option == "--synthetic-benchmark") synthetic = true;
      else if (option == "--i-consent-camera") consent = true;
      else if (option == "--help") {
        std::cout << "Usage: face-unlock-presentation-evaluate --model PATH --synthetic-benchmark\n"
          "  or --model PATH --detector-model PATH --label bona_fide|photo|screen_replay\n"
          "     --i-consent-camera [--camera INDEX] [--seconds 1..5]\n"
          "     [--lighting indoor|dim|backlit|bright]\n"
          "     [--appearance usual|glasses|no_glasses|facial_hair_change|hairstyle_change]\n"
          "Evaluation only: cannot unlock, change PAM, enroll, or save images.\n";
        return 0;
      } else {
        if (++i >= argc) throw std::runtime_error("missing option value");
        const std::string value(argv[i]);
        if (option == "--model") model = value;
        else if (option == "--detector-model") detector_model = value;
        else if (option == "--label") label = value;
        else if (option == "--lighting") lighting = value;
        else if (option == "--appearance") appearance = value;
        else if (option == "--camera" || option == "--seconds") {
          if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("invalid numeric option");
          if (option == "--camera") camera_index = std::stoi(value);
          else seconds = std::stoi(value);
        } else throw std::runtime_error("unknown option");
      }
    }
    if ((lighting != "unspecified" && lighting != "indoor" && lighting != "dim" &&
         lighting != "backlit" && lighting != "bright") ||
        (appearance != "unspecified" && appearance != "usual" && appearance != "glasses" &&
         appearance != "no_glasses" && appearance != "facial_hair_change" && appearance != "hairstyle_change"))
      throw std::runtime_error("invalid evaluation condition; use --help");
    if (model.empty() || camera_index > 255 || seconds < 1 || seconds > 5 ||
        (!synthetic && (!consent || detector_model.empty() ||
        (label != "bona_fide" && label != "photo" && label != "screen_replay"))))
      throw std::runtime_error("use --help; live evaluation requires an explicit label and camera consent");
    cv::setNumThreads(4);
    CpuPresentationVerifier verifier(model);
    std::vector<double> times;
    std::cout << "authentication_permitted: false\nimages_saved: false\n"
      "classifier: anti-spoof-mn3-experimental\n";
    if (synthetic) {
      cv::Mat image(240, 320, CV_8UC3);
      cv::RNG random(12345);
      random.fill(image, cv::RNG::UNIFORM, 20, 230);
      DetectionBox face;
      face.x = 70; face.y = 30; face.w = 160; face.h = 180;
      for (int i = 0; i < 33; ++i) {
        const auto result = verifier.evaluate(image, face);
        if (result.verdict == PresentationVerdict::Unavailable)
          throw std::runtime_error("model inference/output contract failed");
        if (i >= 3) times.push_back(result.elapsed_ms);
      }
      std::cout << "benchmark_input: synthetic_not_accuracy_evidence\n";
    } else {
      auto detector = create_detector("yunet", detector_model);
      CameraLeaseManager camera(camera_index);
      if (!camera.start(seconds * 1000).accepted) throw std::runtime_error("camera lease rejected");
      const auto deadline = Clock::now() + std::chrono::milliseconds(seconds * 1000 + 2500);
      unsigned long long last_frame = 0, frame_number = 0;
      std::map<std::string, int> counts;
      while (Clock::now() < deadline) {
        const auto state = camera.status().state;
        if (state == CameraLeaseState::Failed || state == CameraLeaseState::Idle) break;
        cv::Mat image;
        if (!camera.wait_for_snapshot(image, frame_number, last_frame, 50)) continue;
        last_frame = frame_number;
        const auto detections = detector->detect(image);
        const auto quality = evaluate_frame_quality(image, detections);
        if (!quality.approved) { ++counts["quality_" + quality.reason]; continue; }
        const auto result = verifier.evaluate(image, detections.boxes.front());
        times.push_back(result.elapsed_ms);
        const std::string decision = result.verdict == PresentationVerdict::Live ? "live" :
          result.verdict == PresentationVerdict::Spoof ? "spoof" :
          result.verdict == PresentationVerdict::Uncertain ? "uncertain" : "unavailable";
        ++counts[decision];
      }
      const bool released = camera.stop("presentation_evaluation_complete").released;
      std::cout << "label: " << label << "\nlighting: " << lighting << "\nappearance: " << appearance
        << "\ncamera_released: " << (released ? "true" : "false") << '\n';
      for (const auto& count : counts) std::cout << count.first << "_frames: " << count.second << '\n';
      if (!released) throw std::runtime_error("camera release not confirmed");
    }
    if (times.empty()) {
      std::cout << "evaluation_status: no_qualified_frames\n";
      return 3;
    }
    std::sort(times.begin(), times.end());
    std::cout << "inference_samples: " << times.size()
      << "\npresentation_ms_p50: " << times[times.size() / 2]
      << "\npresentation_ms_p95: " << times[static_cast<size_t>(std::ceil(times.size() * .95)) - 1]
      << "\nevaluation_status: complete_not_validated_for_unlock\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "evaluation_status: failed\nreason: " << error.what() << '\n';
    return 1;
  }
}
