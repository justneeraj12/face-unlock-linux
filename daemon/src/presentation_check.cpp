#include "presentation_check.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <sodium.h>
#include <opencv2/imgproc.hpp>

namespace face_unlock {
cv::Mat presentation_input(const cv::Mat& frame, const DetectionBox& face) {
  if (frame.empty() || frame.type() != CV_8UC3 || face.x < 0 || face.y < 0 ||
      face.w <= 0 || face.h <= 0 || face.x >= frame.cols || face.y >= frame.rows ||
      face.w > frame.cols - face.x || face.h > frame.rows - face.y) {
    throw std::runtime_error("invalid presentation crop");
  }
  // Match the upstream demo's modest contextual expansion; do not align/warp
  // the face or apply gamma/CLAHE before the presentation classifier.
  const int left = static_cast<int>(std::max(0.0, face.x - face.w * 0.05));
  const int top = static_cast<int>(std::max(0.0, face.y - face.h * 0.025));
  const int right = static_cast<int>(std::min(static_cast<double>(frame.cols), face.x + face.w * 1.05));
  const int bottom = static_cast<int>(std::min(static_cast<double>(frame.rows), face.y + face.h * 1.025));
  cv::Mat resized, rgb;
  cv::resize(frame(cv::Rect(left, top, right - left, bottom - top)), resized,
             cv::Size(128, 128), 0, 0, cv::INTER_CUBIC);
  cv::cvtColor(resized, rgb, cv::COLOR_BGR2RGB);
  rgb.convertTo(rgb, CV_32FC3);
  std::vector<cv::Mat> channels;
  cv::split(rgb, channels);
  constexpr double mean[] = {151.2405, 119.5950, 107.8395};
  constexpr double scale[] = {63.0105, 56.4570, 55.0035};
  for (int channel = 0; channel < 3; ++channel)
    channels[channel] = (channels[channel] - mean[channel]) / scale[channel];
  cv::merge(channels, rgb);
  return cv::dnn::blobFromImage(rgb);  // RGB NCHW, normalization already applied.
}

PresentationResult presentation_output(const cv::Mat& output) {
  PresentationResult result;
  if (output.type() != CV_32F || output.dims != 2 ||
      output.rows != 1 || output.cols != 2) return result;
  const double live = output.at<float>(0, 0);
  const double spoof = output.at<float>(0, 1);
  if (!std::isfinite(live) || !std::isfinite(spoof) || live < 0 || live > 1 ||
      spoof < 0 || spoof > 1 || std::abs(live + spoof - 1.0) > 0.001) return result;
  result.live_probability = live;
  result.spoof_probability = spoof;
  // Provisional evaluation thresholds, not a calibrated false-accept guarantee.
  result.verdict = live >= 0.99 ? PresentationVerdict::Live :
    spoof >= 0.90 ? PresentationVerdict::Spoof : PresentationVerdict::Uncertain;
  return result;
}

CpuPresentationVerifier::CpuPresentationVerifier(const std::string& model_path) {
  constexpr size_t model_size = 12270179;
  std::ifstream source(model_path, std::ios::binary | std::ios::ate);
  if (!source || source.tellg() != static_cast<std::streamoff>(model_size))
    throw std::runtime_error("presentation model size mismatch");
  source.seekg(0);
  std::vector<unsigned char> bytes(model_size);
  if (!source.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
    throw std::runtime_error("presentation model read failed");
  // SHA-384 matches the pinned Open Model Zoo manifest; verify before parsing ONNX.
  // The SHA-256 pin below is derived only after checking that upstream checksum.
  unsigned char digest[crypto_hash_sha256_BYTES];
  crypto_hash_sha256(digest, bytes.data(), bytes.size());
  char hexadecimal[crypto_hash_sha256_BYTES * 2 + 1];
  sodium_bin2hex(hexadecimal, sizeof(hexadecimal), digest, sizeof(digest));
  if (std::string(hexadecimal) != "c4c99af04603b62d7e44f6f4daeb33e0daeccc696008c0b1d62f6f5cebbb3262")
    throw std::runtime_error("presentation model checksum mismatch");
  network_ = cv::dnn::readNetFromONNX(bytes);
  if (network_.empty()) throw std::runtime_error("presentation model unavailable");
  network_.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
  network_.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
}

PresentationResult CpuPresentationVerifier::evaluate(const cv::Mat& frame,
                                                     const DetectionBox& face) {
  const auto started = std::chrono::steady_clock::now();
  PresentationResult result;
  try {
    network_.setInput(presentation_input(frame, face), "actual_input_1");
    result = presentation_output(network_.forward("output1"));
  } catch (const std::exception&) {
    result = {};
  }
  result.elapsed_ms = std::chrono::duration<double, std::milli>(
    std::chrono::steady_clock::now() - started).count();
  return result;
}
}  // namespace face_unlock
