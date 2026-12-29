#include "presentation_check.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

int main() {
  using namespace face_unlock;
  DetectionBox face;
  face.x = 10; face.y = 10; face.w = 100; face.h = 100;
  const cv::Mat frame(128, 128, CV_8UC3, cv::Scalar(10, 20, 30));
  const cv::Mat input = presentation_input(frame, face);
  assert(input.dims == 4 && input.size[0] == 1 && input.size[1] == 3 &&
         input.size[2] == 128 && input.size[3] == 128);
  assert(std::abs(input.ptr<float>(0, 0)[0] - (30.0 - 151.2405) / 63.0105) < 0.0001);
  assert(std::abs(input.ptr<float>(0, 2)[0] - (10.0 - 107.8395) / 55.0035) < 0.0001);
  auto scores = [](float live, float spoof) -> cv::Mat { return (cv::Mat_<float>(1, 2) << live, spoof); };
  assert(presentation_output(scores(.999F, .001F)).verdict == PresentationVerdict::Live);
  assert(presentation_output(scores(.01F, .99F)).verdict == PresentationVerdict::Spoof);
  assert(presentation_output(scores(.8F, .2F)).verdict == PresentationVerdict::Uncertain);
  for (const auto& values : {scores(-1, 2), scores(1, 1),
       scores(std::numeric_limits<float>::quiet_NaN(), 0)})
    assert(presentation_output(values).verdict == PresentationVerdict::Unavailable);
  assert(presentation_output(cv::Mat(2, 1, CV_32F)).verdict == PresentationVerdict::Unavailable);
  bool rejected = false;
  face.w = std::numeric_limits<int>::max();
  try { (void)presentation_input(frame, face); } catch (...) { rejected = true; }
  assert(rejected);
  rejected = false;
  try { CpuPresentationVerifier invalid("/dev/null"); } catch (...) { rejected = true; }
  assert(rejected);
  std::cout << "presentation_input_output_contract: ok\n";
}
