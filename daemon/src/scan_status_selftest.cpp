#include "scan_status.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

int main() {
  char directory[] = "/tmp/face-unlock-status-test.XXXXXX";
  assert(::mkdtemp(directory));
  const std::string path = std::string(directory) + "/face-unlock.sock";
  const auto output = std::string(directory) + "/face-unlock-scan-status";
  using face_unlock::ScanDisplayState;
  assert(face_unlock::scan_result_state(false, true, "attempt_limit_reached", 0) == ScanDisplayState::Failed);
  for (int remaining = 2; remaining >= 0; --remaining)
    assert(face_unlock::scan_result_state(false, true, "no_match", remaining) ==
      (remaining > 0 ? ScanDisplayState::Failed : ScanDisplayState::Password));
  assert(face_unlock::scan_result_state(true, true, "matched", 3) == ScanDisplayState::Recognized);
  assert(face_unlock::scan_result_state(true, false, "matched", 3) != ScanDisplayState::Recognized);
  assert(face_unlock::scan_result_state(true, true, "dev_allow_camera_ready", 3) != ScanDisplayState::Recognized);
  assert(face_unlock::publish_scan_status(path, ScanDisplayState::Scanning, 4000));
  assert(face_unlock::read_scan_status(directory) == "Scanning for a face…");
  struct stat info {};
  assert(::stat(output.c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
  for (const auto state : {ScanDisplayState::Recognized, ScanDisplayState::Failed, ScanDisplayState::Password})
    assert(face_unlock::publish_scan_status(path, state, 1000));
  std::ifstream input(output);
  std::string version, state;
  long long expiry;
  input >> version >> state >> expiry;
  assert(version == "1" && state == "password" && expiry > 0);
  // An attacker-controlled output symlink is replaced, never followed.
  const auto target = std::string(directory) + "/keep.txt";
  { std::ofstream keep(target); keep << "keep"; }
  assert(::unlink(output.c_str()) == 0);
  assert(::symlink(target.c_str(), output.c_str()) == 0);
  assert(face_unlock::publish_scan_status(path, ScanDisplayState::Password, 1));
  std::ifstream keep(target);
  std::string contents;
  keep >> contents;
  assert(contents == "keep");
  assert(::chmod(directory, 0755) == 0);
  assert(!face_unlock::publish_scan_status(path, ScanDisplayState::Scanning, 4000));
  assert(::chmod(directory, 0700) == 0);
  std::filesystem::remove_all(directory);
  std::cout << "scan_status_publisher: ok\n";
}
