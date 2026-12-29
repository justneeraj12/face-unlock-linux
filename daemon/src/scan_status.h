#pragma once
#include <string>

namespace face_unlock {
// Display-only metadata. Neither PAM nor the daemon reads this as authority.
enum class ScanDisplayState { Scanning, Recognized, Failed, Password,
                              ScanningOne, ScanningTwo, ScanningThree, LowLight, Overexposed };
bool publish_scan_status(const std::string& socket_path, ScanDisplayState state,
                         int lifetime_ms);
ScanDisplayState scan_result_state(bool authenticated, bool camera_released,
                                   const std::string& reason, int attempts_remaining);
std::string read_scan_status(const std::string& runtime_directory);
}  // namespace face_unlock
