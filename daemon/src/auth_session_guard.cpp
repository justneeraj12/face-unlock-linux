#include "auth_session_guard.h"

#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

namespace face_unlock {
namespace {
std::string process_start(pid_t pid) {
  if (pid <= 0) return {};
  std::ifstream source("/proc/" + std::to_string(pid) + "/stat");
  std::string line;
  if (!std::getline(source, line) || line.size() > 8192) return {};
  const auto close = line.rfind(')');
  if (close == std::string::npos) return {};
  std::istringstream fields(line.substr(close + 1));
  std::string value;
  for (int field = 3; field <= 22; ++field)
    if (!(fields >> value)) return {};
  if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
    return {};
  return value;
}

void clean_exited_sessions(int directory) {
  // Bounded maintenance of our own marker names. Never follow links or remove
  // an entry belonging to a still-live process (including a reused PID).
  const int duplicate = ::dup(directory);
  if (duplicate < 0) return;
  DIR* entries = ::fdopendir(duplicate);
  if (entries == nullptr) { ::close(duplicate); return; }
  for (int count = 0; count < 512; ++count) {
    const auto* entry = ::readdir(entries);
    if (entry == nullptr) break;
    const std::string name(entry->d_name);
    constexpr const char* prefix = "face-unlock-auth-session-";
    if (name.compare(0, 25, prefix) != 0) continue;
    const auto end = name.find('-', 25);
    if (end == std::string::npos) continue;
    const auto pid_text = name.substr(25, end - 25);
    if (pid_text.empty() || pid_text.size() > 10 ||
        pid_text.find_first_not_of("0123456789") != std::string::npos) continue;
    const auto start = name.substr(end + 1);
    if (start.empty() || start.find_first_not_of("0123456789") != std::string::npos) continue;
    try {
      const auto parsed = std::stoll(pid_text);
      if (parsed <= 0 || parsed > 2147483647) continue;
      if (::kill(static_cast<pid_t>(parsed), 0) == 0 || errno != ESRCH) continue;
    } catch (...) { continue; }
    struct stat info {};
    if (::fstatat(directory, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0 &&
        S_ISREG(info.st_mode) && info.st_uid == ::getuid())
      (void)::unlinkat(directory, name.c_str(), 0);
  }
  ::closedir(entries);
}
}  // namespace

bool claim_auth_session(const std::string& runtime_directory, pid_t peer_pid) {
  const auto start = process_start(peer_pid);
  if (start.empty()) return false;
  const int directory = ::open(runtime_directory.c_str(),
    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (directory < 0) return false;
  struct stat info {};
  if (::fstat(directory, &info) != 0 || info.st_uid != ::getuid() ||
      (info.st_mode & 0077) != 0) {
    ::close(directory);
    return false;
  }
  clean_exited_sessions(directory);
  const std::string name = "face-unlock-auth-session-" + std::to_string(peer_pid) + "-" + start;
  const int marker = ::openat(directory, name.c_str(),
    O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  bool claimed = false;
  if (marker >= 0) {
    // Persist the reservation before any camera work. Crash/timeout => password.
    const bool synced = ::fsync(marker) == 0;
    claimed = ::close(marker) == 0 && synced && ::fsync(directory) == 0;
  }
  ::close(directory);
  return claimed;
}
}  // namespace face_unlock
