#include "scan_status.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace face_unlock {
ScanDisplayState scan_result_state(bool authenticated, bool camera_released,
                                   const std::string& reason, int attempts_remaining) {
  if (authenticated && camera_released && reason == "matched") return ScanDisplayState::Recognized;
  if (reason == "attempt_limit_reached") return ScanDisplayState::Failed;
  return attempts_remaining > 0 ? ScanDisplayState::Failed : ScanDisplayState::Password;
}

std::string read_scan_status(const std::string& runtime_directory) {
  const std::string fallback = "Enter password to unlock";
  const int directory = ::open(runtime_directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (directory < 0) return fallback;
  struct stat info {};
  const bool private_directory = ::fstat(directory, &info) == 0 &&
    info.st_uid == ::getuid() && (info.st_mode & 0077) == 0;
  const int fd = private_directory ? ::openat(directory, "face-unlock-scan-status",
    O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
  ::close(directory);
  if (fd < 0) return fallback;
  const bool valid_file = ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
    info.st_uid == ::getuid() && (info.st_mode & 0077) == 0 && info.st_size <= 128;
  char buffer[129] {};
  ssize_t size = -1;
  if (valid_file) {
    do { size = ::read(fd, buffer, sizeof(buffer)); } while (size < 0 && errno == EINTR);
  }
  ::close(fd);
  if (size <= 0 || size > 128) return fallback;
  std::istringstream data(std::string(buffer, static_cast<size_t>(size)));
  std::string version, state, extra;
  long long expiry = 0;
  if (!(data >> version >> state >> expiry) || (data >> extra) || version != "1") return fallback;
  timespec now {};
  if (::clock_gettime(CLOCK_BOOTTIME, &now) != 0) return fallback;
  const long long now_ms = now.tv_sec * 1000LL + now.tv_nsec / 1000000;
  if (expiry <= now_ms || expiry > now_ms + 30000) return fallback;
  if (state == "scanning") return "Scanning for a face…";
  if (state == "scanning_1") return "Scanning for a face… 1/3";
  if (state == "scanning_2") return "Scanning for a face… 2/3";
  if (state == "scanning_3") return "Scanning for a face… 3/3";
  if (state == "low_light") return "More light needed · Password available";
  if (state == "overexposed") return "Reduce glare · Password available";
  // Recognition is not confirmation that the compositor unlocked.
  if (state == "recognized") return "Face recognized";
  if (state == "failed") return "Failed · Enter password to unlock";
  return fallback;
}

bool publish_scan_status(const std::string& socket_path, ScanDisplayState state,
                         int lifetime_ms) {
  const auto separator = socket_path.find_last_of('/');
  if (separator == std::string::npos) return false;
  const auto directory = socket_path.substr(0, separator);
  const int directory_fd = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (directory_fd < 0) return false;
  struct stat info {};
  if (::fstat(directory_fd, &info) != 0 || info.st_uid != ::getuid() || (info.st_mode & 0077) != 0) {
    ::close(directory_fd);
    return false;
  }
  const char* name = "password";
  switch (state) {
    case ScanDisplayState::Scanning: name = "scanning"; break;
    case ScanDisplayState::Recognized: name = "recognized"; break;
    case ScanDisplayState::Failed: name = "failed"; break;
    case ScanDisplayState::Password: break;
    case ScanDisplayState::ScanningOne: name = "scanning_1"; break;
    case ScanDisplayState::ScanningTwo: name = "scanning_2"; break;
    case ScanDisplayState::ScanningThree: name = "scanning_3"; break;
    case ScanDisplayState::LowLight: name = "low_light"; break;
    case ScanDisplayState::Overexposed: name = "overexposed"; break;
  }
  timespec now {};
  if (::clock_gettime(CLOCK_BOOTTIME, &now) != 0) {
    ::close(directory_fd);
    return false;
  }
  const long long expiry = now.tv_sec * 1000LL + now.tv_nsec / 1000000 +
    std::clamp(lifetime_ms, 0, 30000);
  const std::string payload = "1 " + std::string(name) + " " + std::to_string(expiry) + "\n";
  // An exclusive, private temporary file prevents following a pre-existing link.
  // All final operations are relative to the validated runtime directory.
  std::string temporary = ".face-unlock-status-" + std::to_string(::getpid());
  const int fd = ::openat(directory_fd, temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) {
    ::close(directory_fd);
    return false;
  }
  size_t offset = 0;
  while (offset < payload.size()) {
    const auto written = ::write(fd, payload.data() + offset, payload.size() - offset);
    if (written < 0 && errno == EINTR) continue;
    if (written <= 0) break;
    offset += static_cast<size_t>(written);
  }
  const bool closed = ::close(fd) == 0;
  const bool ok = offset == payload.size() && closed &&
    ::renameat(directory_fd, temporary.c_str(), directory_fd, "face-unlock-scan-status") == 0;
  if (!ok) (void)::unlinkat(directory_fd, temporary.c_str(), 0);
  ::close(directory_fd);
  return ok;
}
}  // namespace face_unlock
