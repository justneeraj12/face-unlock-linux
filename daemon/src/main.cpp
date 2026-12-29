#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>

#include <cerrno>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/resource.h>
#include <sys/prctl.h>

#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>

#include "camera_lease.h"
#include "auth_session_guard.h"
#include "detector.h"
#include "lockscreen_auth.h"
#include "scan_status.h"
#include "template_crypto.h"

#ifdef FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT
#include "enrollment_controller.h"
#include "recognizer.h"
#endif

#ifdef FACE_UNLOCK_HAVE_NATIVE_AUTHENTICATION
#include "authentication_controller.h"
#include "profile_storage.h"
#endif

#include <sodium.h>

#ifdef FACE_UNLOCK_WITH_TORCH
#include <torch/script.h>
#include <torch/torch.h>
#endif

#ifndef FACE_UNLOCK_VERSION
#define FACE_UNLOCK_VERSION "development"
#endif

namespace {

std::string read_text_file(const std::string& path);

std::atomic<bool> g_running{true};
std::string g_detector_backend = "noop";

#ifdef FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT
using EnrollmentControllerHandle = face_unlock::EnrollmentController;
using FaceEmbedderHandle = face_unlock::FaceEmbedder;
#else
struct EnrollmentControllerHandle {};
struct FaceEmbedderHandle {};
#endif

#ifdef FACE_UNLOCK_HAVE_NATIVE_AUTHENTICATION
using AuthenticationControllerHandle = face_unlock::AuthenticationController;
#else
struct AuthenticationControllerHandle {};
#endif

void handle_signal(int signal_number) {
  (void)signal_number;
  g_running = false;
}

struct Options {
  int camera_index = 0;
  bool camera_index_set = false;
  bool loop = false;
  bool serve = false;
  bool daemon = false;
  bool model_test = false;
  std::string model_path = "models/embedding_stub.pt";
  std::string detector_backend = "noop";
  bool detector_backend_set = false;
  std::string detector_model_path;
  bool detector_model_path_set = false;
  std::string recognizer_model_path;
  bool recognizer_model_path_set = false;
};

struct AppConfig {
  bool loaded = false;
  std::string path;
  int camera_index = 0;
  int max_auth_attempts = 3;
  int cpu_threads = 4;
  std::string detector_backend = "noop";
  std::string detector_model_path;
  std::string recognizer_model_path;
  std::string presentation_model_path;
  bool authentication_enabled = false;
  double authentication_threshold = 0.50;
  int authentication_timeout_ms = 2800;
  int authentication_required_matches = 2;
};

struct AuthState {
  explicit AuthState(int max_attempts_in)
      : max_attempts(max_attempts_in) {}

  std::mutex mutex;
  int max_attempts = 3;
  int failed_attempts = 0;
  static constexpr int cooldown_ms = 30000;
  std::chrono::steady_clock::time_point lockout_until {};

  void refresh_locked() {
    if (failed_attempts >= max_attempts &&
        lockout_until != std::chrono::steady_clock::time_point{} &&
        std::chrono::steady_clock::now() >= lockout_until) {
      failed_attempts = 0;
      lockout_until = std::chrono::steady_clock::time_point{};
    }
  }

  int remaining_locked() const {
    const int remaining = max_attempts - failed_attempts;
    return remaining > 0 ? remaining : 0;
  }

  void reset() {
    std::lock_guard<std::mutex> lock(mutex);
    failed_attempts = 0;
    lockout_until = std::chrono::steady_clock::time_point{};
  }

  int record_failure_and_remaining() {
    std::lock_guard<std::mutex> lock(mutex);
    refresh_locked();

    if (failed_attempts < max_attempts) {
      ++failed_attempts;
      if (failed_attempts >= max_attempts) {
        lockout_until = std::chrono::steady_clock::now() +
          std::chrono::milliseconds(cooldown_ms);
      }
    }

    return remaining_locked();
  }

  bool too_many_attempts() {
    std::lock_guard<std::mutex> lock(mutex);
    refresh_locked();
    return failed_attempts >= max_attempts;
  }

  int failed_count() {
    std::lock_guard<std::mutex> lock(mutex);
    refresh_locked();
    return failed_attempts;
  }

  int remaining() {
    std::lock_guard<std::mutex> lock(mutex);
    refresh_locked();
    return remaining_locked();
  }

  int retry_after_ms() {
    std::lock_guard<std::mutex> lock(mutex);
    refresh_locked();
    if (failed_attempts < max_attempts ||
        lockout_until == std::chrono::steady_clock::time_point{}) {
      return 0;
    }
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
      lockout_until - std::chrono::steady_clock::now()
    ).count();
    return remaining > 0 ? static_cast<int>(remaining) : 0;
  }
};

std::string get_runtime_dir() {
  const char* xdg_runtime_dir = std::getenv("XDG_RUNTIME_DIR");

  if (xdg_runtime_dir != nullptr && std::string(xdg_runtime_dir).size() > 0) {
    return std::string(xdg_runtime_dir);
  }

  return "/run/user/" + std::to_string(getuid());
}

std::string get_socket_path() {
  return get_runtime_dir() + "/face-unlock.sock";
}

std::string get_default_config_path() {
  const char* home = std::getenv("HOME");

  if (home == nullptr || std::string(home).empty()) {
    return "";
  }

  return std::string(home) + "/.config/face-unlock/config.json";
}

std::string get_default_template_path() {
  const char* home = std::getenv("HOME");

  if (home == nullptr || std::string(home).empty()) {
    return "";
  }

  return std::string(home) + "/.local/share/face-unlock/template.enc";
}

bool template_file_exists() {
  const std::string path = get_default_template_path();

  if (path.empty()) {
    return false;
  }

  return std::filesystem::is_regular_file(path);
}

std::string template_json_fields() {
  return std::string(",\"template\":\"") +
    (template_file_exists() ? "present" : "missing") +
    "\"";
}

std::string get_default_enrollment_manifest_path() {
  const char* home = std::getenv("HOME");

  if (home == nullptr || std::string(home).empty()) {
    return "";
  }

  return std::string(home) + "/.local/share/face-unlock/enrollment.json";
}

std::string compact_metadata_text(const std::string& input) {
  std::string compact;
  compact.reserve(input.size());

  for (char ch : input) {
    if (ch != ' ' && ch != '\n' && ch != '\r' && ch != '\t') {
      compact.push_back(ch);
    }
  }

  return compact;
}

std::string enrollment_status_value() {
  const std::string path = get_default_enrollment_manifest_path();

  if (path.empty()) {
    return "missing";
  }

  if (!std::filesystem::is_regular_file(path)) {
    return "missing";
  }

  const std::string content = read_text_file(path);

  if (content.empty()) {
    return "unreadable";
  }

  const std::string compact = compact_metadata_text(content);

  if (compact.find("\"placeholder_only\":true") != std::string::npos) {
    return "placeholder";
  }

  if (compact.find("\"real_biometric_template\":true") != std::string::npos &&
      compact.find("\"enrollment_complete\":true") != std::string::npos) {
    return "real";
  }

  return "present_unknown";
}

std::string enrollment_json_fields() {
  return std::string(",\"enrollment\":\"") + enrollment_status_value() + "\"";
}

std::string get_default_key_path() {
  const char* home = std::getenv("HOME");

  if (home == nullptr || std::string(home).empty()) {
    return "";
  }

  return std::string(home) + "/.local/share/face-unlock/template.key";
}

bool key_file_exists() {
  const std::string path = get_default_key_path();

  if (path.empty()) {
    return false;
  }

  return std::filesystem::is_regular_file(path);
}

std::string manifest_key_storage_status() {
  const std::string path = get_default_enrollment_manifest_path();

  if (path.empty() || !std::filesystem::is_regular_file(path)) {
    return "manifest_missing";
  }

  const std::string content = read_text_file(path);

  if (content.empty()) {
    return "manifest_unreadable";
  }

  const std::string compact = compact_metadata_text(content);

  if (compact.find("\"key_storage\":\"local_development_key_file\"") != std::string::npos) {
    return "local_development_key_file";
  }

  if (compact.find("\"key_storage\":\"discarded_random_key\"") != std::string::npos) {
    return "discarded_random_key";
  }

  return "unknown";
}

std::string decryptability_status_value() {
  if (!template_file_exists()) {
    return "template_missing";
  }

  const std::string key_storage = manifest_key_storage_status();

  if (key_storage == "local_development_key_file") {
    return key_file_exists() ? "possible_with_dev_key" : "key_missing";
  }

  if (key_storage == "discarded_random_key") {
    return "not_possible_discarded_key";
  }

  return "unknown";
}

std::string key_json_fields() {
  return std::string(",\"key\":\"") +
    (key_file_exists() ? "present" : "missing") +
    "\",\"decryptability\":\"" +
    decryptability_status_value() +
    "\",\"key_storage\":\"" +
    manifest_key_storage_status() +
    "\"";
}

bool read_dev_key_bytes(std::vector<unsigned char>& key) {
  const std::string path = get_default_key_path();

  if (path.empty()) {
    return false;
  }

  std::string error;

  if (!face_unlock::read_file_bytes(path, key, error, true)) {
    if (!key.empty()) sodium_memzero(key.data(), key.size());
    key.clear();
    return false;
  }

  if (key.size() != crypto_secretbox_KEYBYTES) {
    if (!key.empty()) sodium_memzero(key.data(), key.size());
    key.clear();
    return false;
  }
  return true;
}

std::string template_decrypt_status_value() {
  const std::string decryptability = decryptability_status_value();

  if (decryptability == "template_missing") {
    return "template_missing";
  }

  if (decryptability == "not_possible_discarded_key") {
    return "not_possible_discarded_key";
  }

  if (decryptability == "key_missing") {
    return "key_missing";
  }

  if (decryptability != "possible_with_dev_key") {
    return "not_checked";
  }

  std::vector<unsigned char> key;

  if (!read_dev_key_bytes(key)) {
    return "key_unavailable";
  }

  std::vector<unsigned char> encrypted;
  std::string error;

  if (!face_unlock::read_file_bytes(get_default_template_path(), encrypted, error, true)) {
    sodium_memzero(key.data(), key.size());
    return "template_read_failed";
  }

  try {
    face_unlock::EncryptedBlob blob;
    blob.bytes = std::move(encrypted);

    std::vector<unsigned char> plaintext =
      face_unlock::decrypt_template_bytes(blob, key);
    sodium_memzero(key.data(), key.size());
    sodium_memzero(plaintext.data(), plaintext.size());
    return "ok";
  } catch (const std::exception&) {
    sodium_memzero(key.data(), key.size());
    return "failed";
  }
}

std::string template_decrypt_json_fields() {
  return std::string(",\"template_decrypt\":\"") +
    template_decrypt_status_value() +
    "\"";
}


std::string read_text_file(const std::string& path) {
  std::vector<unsigned char> bytes;
  std::string error;
  if (!face_unlock::read_file_bytes(path, bytes, error)) return "";
  return std::string(bytes.begin(), bytes.end());
}

std::optional<int> extract_int_config_value(
  const std::string& content,
  const std::string& key
) {
  const std::string quoted_key = "\"" + key + "\"";
  const std::size_t key_pos = content.find(quoted_key);

  if (key_pos == std::string::npos) {
    return std::nullopt;
  }

  const std::size_t colon_pos = content.find(':', key_pos);

  if (colon_pos == std::string::npos) {
    return std::nullopt;
  }

  std::size_t value_pos = colon_pos + 1;

  while (value_pos < content.size() &&
         (content[value_pos] == ' ' ||
          content[value_pos] == '\n' ||
          content[value_pos] == '\r' ||
          content[value_pos] == '\t')) {
    ++value_pos;
  }

  if (value_pos >= content.size()) {
    return std::nullopt;
  }

  char* end_ptr = nullptr;
  const long value = std::strtol(content.c_str() + value_pos, &end_ptr, 10);

  if (end_ptr == content.c_str() + value_pos) {
    return std::nullopt;
  }

  return static_cast<int>(value);
}

std::optional<std::string> extract_string_config_value(
  const std::string& content,
  const std::string& key
) {
  const std::string quoted_key = "\"" + key + "\"";
  const std::size_t key_pos = content.find(quoted_key);

  if (key_pos == std::string::npos) {
    return std::nullopt;
  }

  const std::size_t colon_pos = content.find(':', key_pos);

  if (colon_pos == std::string::npos) {
    return std::nullopt;
  }

  std::size_t value_pos = colon_pos + 1;

  while (value_pos < content.size() &&
         (content[value_pos] == ' ' ||
          content[value_pos] == '\n' ||
          content[value_pos] == '\r' ||
          content[value_pos] == '\t')) {
    ++value_pos;
  }

  if (value_pos >= content.size() || content[value_pos] != '"') {
    return std::nullopt;
  }

  ++value_pos;
  std::size_t end_pos = value_pos;

  while (end_pos < content.size() && content[end_pos] != '"') {
    ++end_pos;
  }

  if (end_pos >= content.size()) {
    return std::nullopt;
  }

  return content.substr(value_pos, end_pos - value_pos);
}

std::optional<double> extract_double_config_value(
  const std::string& content,
  const std::string& key
) {
  const std::string quoted_key = "\"" + key + "\"";
  const std::size_t key_pos = content.find(quoted_key);
  if (key_pos == std::string::npos) return std::nullopt;
  const std::size_t colon_pos = content.find(':', key_pos);
  if (colon_pos == std::string::npos) return std::nullopt;
  const char* start = content.c_str() + colon_pos + 1;
  char* end = nullptr;
  const double value = std::strtod(start, &end);
  if (end == start || !std::isfinite(value)) return std::nullopt;
  return value;
}

std::optional<bool> extract_bool_config_value(
  const std::string& content,
  const std::string& key
) {
  const std::string quoted_key = "\"" + key + "\"";
  const std::size_t key_pos = content.find(quoted_key);
  if (key_pos == std::string::npos) return std::nullopt;
  const std::size_t colon_pos = content.find(':', key_pos);
  if (colon_pos == std::string::npos) return std::nullopt;
  std::size_t value_pos = colon_pos + 1;
  while (value_pos < content.size() &&
         (content[value_pos] == ' ' || content[value_pos] == '\n' ||
          content[value_pos] == '\r' || content[value_pos] == '\t')) {
    ++value_pos;
  }
  if (content.compare(value_pos, 4, "true") == 0) return true;
  if (content.compare(value_pos, 5, "false") == 0) return false;
  return std::nullopt;
}

AppConfig load_app_config() {
  AppConfig config;
  config.path = get_default_config_path();

  if (config.path.empty()) {
    return config;
  }

  const std::string content = read_text_file(config.path);

  if (content.empty()) {
    return config;
  }

  config.loaded = true;

  const auto cpu_threads = extract_int_config_value(content, "cpu_threads");
  if (cpu_threads && *cpu_threads >= 1 && *cpu_threads <= 8)
    config.cpu_threads = *cpu_threads;

  const std::optional<int> camera_index =
    extract_int_config_value(content, "camera_index");

  if (camera_index.has_value() && camera_index.value() >= 0) {
    config.camera_index = camera_index.value();
  }

  const std::optional<int> max_auth_attempts =
    extract_int_config_value(content, "max_auth_attempts");

  if (max_auth_attempts.has_value() &&
      max_auth_attempts.value() >= 1 &&
      max_auth_attempts.value() <= 10) {
    config.max_auth_attempts = max_auth_attempts.value();
  }

  const std::optional<std::string> detector_backend =
    extract_string_config_value(content, "detector_backend");

  if (detector_backend.has_value()) {
    config.detector_backend = detector_backend.value();
  }

  const std::optional<std::string> detector_model_path =
    extract_string_config_value(content, "detector_model_path");

  if (detector_model_path.has_value()) {
    config.detector_model_path = detector_model_path.value();
  }

  const std::optional<std::string> recognizer_model_path =
    extract_string_config_value(content, "recognizer_model_path");

  if (recognizer_model_path.has_value()) {
    config.recognizer_model_path = recognizer_model_path.value();
  }
  const auto presentation_model_path = extract_string_config_value(content, "presentation_model_path");
  if (presentation_model_path) config.presentation_model_path = *presentation_model_path;

  const std::optional<bool> authentication_enabled =
    extract_bool_config_value(content, "authentication_enabled");
  if (authentication_enabled.has_value()) {
    config.authentication_enabled = authentication_enabled.value();
  }

  const std::optional<double> authentication_threshold =
    extract_double_config_value(content, "authentication_threshold");
  if (authentication_threshold.has_value() &&
      authentication_threshold.value() >= 0.363 &&
      authentication_threshold.value() <= 0.95) {
    config.authentication_threshold = authentication_threshold.value();
  }

  const std::optional<int> authentication_timeout_ms =
    extract_int_config_value(content, "authentication_timeout_ms");
  if (authentication_timeout_ms.has_value() &&
      authentication_timeout_ms.value() >= 500 &&
      authentication_timeout_ms.value() <= 5000) {
    config.authentication_timeout_ms = authentication_timeout_ms.value();
  }

  const std::optional<int> authentication_required_matches =
    extract_int_config_value(content, "authentication_required_matches");
  if (authentication_required_matches.has_value() &&
      authentication_required_matches.value() >= 1 &&
      authentication_required_matches.value() <= 3) {
    config.authentication_required_matches =
      authentication_required_matches.value();
  }

  return config;
}


void print_usage(const char* program_name) {
  std::cout << "Usage: " << program_name
            << " [--camera INDEX] [--loop] [--serve] [--daemon]\n";
  std::cout << "Options:\n";
  std::cout << "  --camera, -c INDEX   Camera index to open. Default: 0\n";
  std::cout << "  --loop               Keep reading frames until Ctrl+C\n";
  std::cout << "  --serve              Run local UNIX socket server until Ctrl+C\n";
  std::cout << "  --daemon             Run on-demand camera lease and socket server\n";
  std::cout << "  --model-test         Load TorchScript model and run dummy forward pass\n";
  std::cout << "  --model PATH         TorchScript model path. Default: models/embedding_stub.pt\n";
  std::cout << "  --detector NAME      Detector backend: noop, haar, or yunet when compiled\n";
  std::cout << "  --detector-model PATH  YuNet ONNX model path\n";
  std::cout << "  --recognizer-model PATH  SFace ONNX model path for enrollment\n";
  std::cout << "  --version            Show the program version\n";
  std::cout << "  --opencv-version     Show the linked OpenCV build version\n";
  std::cout << "  --help, -h           Show this help text\n";
}

Options parse_options(int argc, char** argv) {
  Options options;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];

    if ((arg == "--camera" || arg == "-c") && i + 1 < argc) {
      options.camera_index = std::atoi(argv[i + 1]);
      options.camera_index_set = true;
      ++i;
    } else if (arg == "--loop") {
      options.loop = true;
    } else if (arg == "--serve") {
      options.serve = true;
    } else if (arg == "--daemon") {
      options.daemon = true;
    } else if (arg == "--model-test") {
      options.model_test = true;
    } else if (arg == "--model" && i + 1 < argc) {
      options.model_path = argv[i + 1];
      ++i;
    } else if (arg == "--detector" && i + 1 < argc) {
      options.detector_backend = argv[i + 1];
      options.detector_backend_set = true;
      ++i;
    } else if (arg == "--detector-model" && i + 1 < argc) {
      options.detector_model_path = argv[i + 1];
      options.detector_model_path_set = true;
      ++i;
    } else if (arg == "--recognizer-model" && i + 1 < argc) {
      options.recognizer_model_path = argv[i + 1];
      options.recognizer_model_path_set = true;
      ++i;
    } else if (arg == "--opencv-version") {
      std::cout << CV_VERSION << '\n';
      std::exit(0);
    } else if (arg == "--version") {
      std::cout << FACE_UNLOCK_VERSION << '\n';
      std::exit(0);
    } else if (arg == "--help" || arg == "-h") {
      print_usage(argv[0]);
      std::exit(0);
    } else {
      std::cerr << "unknown_argument: " << arg << '\n';
      print_usage(argv[0]);
      std::exit(1);
    }
  }

  const int mode_count =
    static_cast<int>(options.loop) +
    static_cast<int>(options.serve) +
    static_cast<int>(options.daemon) +
    static_cast<int>(options.model_test);

  if (mode_count > 1) {
    std::cerr << "error: choose only one of --loop, --serve, --daemon, or --model-test\n";
    std::exit(1);
  }

  return options;
}

bool open_camera(cv::VideoCapture& camera, int camera_index) {
  std::cout << "camera_index: " << camera_index << '\n';

  if (!camera.open(camera_index, cv::CAP_V4L2)) {
    std::cout << "camera_status: open_failed" << '\n';
    return false;
  }

  camera.set(cv::CAP_PROP_FRAME_WIDTH, 640);
  camera.set(cv::CAP_PROP_FRAME_HEIGHT, 480);

  std::cout << "camera_status: opened" << '\n';
  return true;
}

bool read_frame_with_warmup(cv::VideoCapture& camera, cv::Mat& frame) {
  for (int attempt = 1; attempt <= 30; ++attempt) {
    if (camera.read(frame) && !frame.empty()) {
      return true;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }

  return false;
}

bool run_one_shot(cv::VideoCapture& camera) {
  cv::Mat frame;

  if (!read_frame_with_warmup(camera, frame)) {
    std::cout << "frame_status: read_failed" << '\n';
    return false;
  }

  std::cout << "frame_status: ok" << '\n';
  std::cout << "frame_width: " << frame.cols << '\n';
  std::cout << "frame_height: " << frame.rows << '\n';
  std::cout << "frame_channels: " << frame.channels() << '\n';

  return true;
}

bool run_loop(cv::VideoCapture& camera) {
  std::cout << "loop_status: started" << '\n';
  std::cout << "stop_hint: press Ctrl+C to stop" << '\n';

  using clock = std::chrono::steady_clock;

  auto last_report = clock::now();
  unsigned long long frames_total = 0;
  unsigned long long frames_since_report = 0;

  while (g_running) {
    cv::Mat frame;

    if (!camera.read(frame) || frame.empty()) {
      std::cout << "loop_warning: empty_frame" << '\n';
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      continue;
    }

    ++frames_total;
    ++frames_since_report;

    const auto now = clock::now();
    const auto elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report)
        .count();

    if (elapsed_ms >= 1000) {
      const double fps = 1000.0 * static_cast<double>(frames_since_report) /
                         static_cast<double>(elapsed_ms);

      std::cout << "loop_report:"
                << " frames_total=" << frames_total
                << " fps=" << fps
                << " width=" << frame.cols
                << " height=" << frame.rows
                << " channels=" << frame.channels()
                << '\n';

      frames_since_report = 0;
      last_report = now;
    }
  }

  std::cout << "loop_status: stopping" << '\n';
  std::cout << "frames_total: " << frames_total << '\n';
  return frames_total > 0;
}

int create_server_socket(const std::string& socket_path) {
  const int server_fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);

  if (server_fd < 0) {
    std::cerr << "socket_error: " << std::strerror(errno) << '\n';
    return -1;
  }

  ::unlink(socket_path.c_str());

  sockaddr_un address {};
  address.sun_family = AF_UNIX;

  if (socket_path.size() >= sizeof(address.sun_path)) {
    std::cerr << "socket_path_error: path_too_long\n";
    ::close(server_fd);
    return -1;
  }

  std::strncpy(address.sun_path, socket_path.c_str(), sizeof(address.sun_path) - 1);

  const mode_t old_umask = ::umask(0077);

  if (::bind(server_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
    std::cerr << "bind_error: " << std::strerror(errno) << '\n';
    ::umask(old_umask);
    ::close(server_fd);
    return -1;
  }

  ::umask(old_umask);

  if (::chmod(socket_path.c_str(), 0600) < 0) {
    std::cerr << "chmod_warning: " << std::strerror(errno) << '\n';
  }

  if (::listen(server_fd, 8) < 0) {
    std::cerr << "listen_error: " << std::strerror(errno) << '\n';
    ::close(server_fd);
    ::unlink(socket_path.c_str());
    return -1;
  }

  return server_fd;
}

bool get_peer_credentials(int client_fd, ucred& credentials) {
  std::memset(&credentials, 0, sizeof(credentials));

  socklen_t length = sizeof(credentials);

  if (::getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) < 0) {
    std::cerr << "peer_credentials_error: " << std::strerror(errno) << '\n';
    return false;
  }

  return true;
}

void write_json_response(int client_fd, const std::string& response) {
  constexpr int response_timeout_ms = 750;
  const auto deadline = std::chrono::steady_clock::now() +
    std::chrono::milliseconds(response_timeout_ms);
  std::size_t offset = 0;

  while (offset < response.size()) {
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
      deadline - std::chrono::steady_clock::now()
    ).count();
    if (remaining <= 0) {
      std::cerr << "write_warning: response_timeout\n";
      return;
    }

    pollfd pfd {};
    pfd.fd = client_fd;
    pfd.events = POLLOUT;
    const int poll_result = ::poll(&pfd, 1, static_cast<int>(remaining));
    if (poll_result < 0 && errno == EINTR) continue;
    if (poll_result <= 0 || (pfd.revents & POLLOUT) == 0) {
      std::cerr << "write_warning: response_unavailable\n";
      return;
    }

    const ssize_t bytes_written = ::send(
      client_fd,
      response.data() + offset,
      response.size() - offset,
      MSG_NOSIGNAL
    );
    if (bytes_written < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (bytes_written <= 0) {
      std::cerr << "write_warning: " << std::strerror(errno) << '\n';
      return;
    }
    offset += static_cast<std::size_t>(bytes_written);
  }
}

bool read_client_request(
  int client_fd,
  std::string& request,
  std::string& failure_reason
) {
  constexpr std::size_t max_request_bytes = 1024;
  constexpr int request_timeout_ms = 750;
  const auto deadline = std::chrono::steady_clock::now() +
    std::chrono::milliseconds(request_timeout_ms);
  request.clear();

  while (request.size() < max_request_bytes) {
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
      deadline - std::chrono::steady_clock::now()
    ).count();
    if (remaining <= 0) {
      failure_reason = "client_request_timeout";
      return false;
    }

    pollfd pfd {};
    pfd.fd = client_fd;
    pfd.events = POLLIN;
    const int poll_result = ::poll(&pfd, 1, static_cast<int>(remaining));
    if (poll_result < 0 && errno == EINTR) continue;
    if (poll_result == 0) {
      failure_reason = "client_request_timeout";
      return false;
    }
    if (poll_result < 0 || (pfd.revents & POLLIN) == 0) {
      failure_reason = "client_request_unavailable";
      return false;
    }

    char buffer[256];
    const std::size_t available = max_request_bytes - request.size();
    const ssize_t bytes_read = ::read(
      client_fd,
      buffer,
      std::min(sizeof(buffer), available)
    );
    if (bytes_read < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (bytes_read <= 0) {
      failure_reason = "client_request_incomplete";
      return false;
    }
    request.append(buffer, static_cast<std::size_t>(bytes_read));

    const std::size_t newline = request.find('\n');
    if (newline != std::string::npos) {
      request.resize(newline + 1);
      return true;
    }
  }

  failure_reason = "client_request_too_large";
  return false;
}

bool root_auth_peer_enabled() {
  const char* value = std::getenv("FACE_UNLOCK_ALLOW_ROOT_AUTH");

  return value != nullptr && std::string(value) == "1";
}

std::string peer_policy_decision(
  const ucred& credentials,
  const std::string& operation
) {
  const uid_t daemon_uid = getuid();

  if (credentials.uid == daemon_uid) {
    return "allow_same_uid";
  }

  // sudo/PAM may connect as root.
  //
  // Root auth peers are allowed only when explicitly enabled.
  // This keeps sudo integration opt-in.
  if (credentials.uid == 0 && operation == "auth" && root_auth_peer_enabled()) {
    return "allow_root_auth";
  }

  if (credentials.uid == 0 && operation == "auth") {
    return "reject_root_auth_disabled";
  }

  return "reject";
}

bool peer_is_allowed_for_operation(
  const ucred& credentials,
  const std::string& operation
) {
  return peer_policy_decision(credentials, operation) != "reject";
}

struct CameraStatus {
  std::string state = "not_attached";
  std::string lease_state = "unavailable";
  unsigned long long lease_generation = 0;
  unsigned long long frames_total = 0;
  unsigned long long lease_frames = 0;
  bool camera_open = false;
  int frame_width = 0;
  int frame_height = 0;
  int frame_channels = 0;
  int open_latency_ms = -1;
  int first_frame_latency_ms = -1;
  std::string release_reason = "not_attached";
};

CameraStatus get_camera_status(
  face_unlock::CameraLeaseManager* frame_store
) {
  CameraStatus status;
  if (frame_store == nullptr) {
    return status;
  }

  const face_unlock::CameraLeaseStatus lease = frame_store->status();
  status.lease_state = face_unlock::camera_lease_state_name(lease.state);
  status.lease_generation = lease.generation;
  status.frames_total = lease.frames_total;
  status.lease_frames = lease.lease_frames;
  status.camera_open = lease.camera_open;
  status.frame_width = lease.frame_width;
  status.frame_height = lease.frame_height;
  status.frame_channels = lease.frame_channels;
  status.open_latency_ms = lease.open_latency_ms;
  status.first_frame_latency_ms = lease.first_frame_latency_ms;
  status.release_reason = lease.release_reason;

  switch (lease.state) {
    case face_unlock::CameraLeaseState::Idle:
      status.state = "idle";
      break;
    case face_unlock::CameraLeaseState::Opening:
      status.state = "opening";
      break;
    case face_unlock::CameraLeaseState::Active:
      status.state = lease.frame_available ? "ready" : "warming";
      break;
    case face_unlock::CameraLeaseState::Stopping:
      status.state = "stopping";
      break;
    case face_unlock::CameraLeaseState::Failed:
      status.state = "error";
      break;
  }
  return status;
}

std::string camera_status_json_fields(const CameraStatus& camera_status) {
  std::string fields =
    ",\"camera\":\"" + camera_status.state + "\""
    + ",\"camera_open\":" +
      std::string(camera_status.camera_open ? "true" : "false")
    + ",\"camera_lease_state\":\"" + camera_status.lease_state + "\""
    + ",\"camera_lease_generation\":" +
      std::to_string(camera_status.lease_generation)
    + ",\"frames_total\":" + std::to_string(camera_status.frames_total)
    + ",\"lease_frames\":" + std::to_string(camera_status.lease_frames)
    + ",\"camera_release_reason\":\"" +
      camera_status.release_reason + "\"";

  if (camera_status.open_latency_ms >= 0) {
    fields += ",\"camera_open_ms\":" +
      std::to_string(camera_status.open_latency_ms);
  }
  if (camera_status.first_frame_latency_ms >= 0) {
    fields += ",\"camera_first_frame_ms\":" +
      std::to_string(camera_status.first_frame_latency_ms);
  }
  if (camera_status.state == "ready") {
    fields +=
      ",\"frame_width\":" + std::to_string(camera_status.frame_width)
      + ",\"frame_height\":" + std::to_string(camera_status.frame_height)
      + ",\"frame_channels\":" + std::to_string(camera_status.frame_channels);
  }
  return fields;
}

std::string compact_jsonish(const std::string& request) {
  std::string compact;
  compact.reserve(request.size());

  for (char ch : request) {
    if (ch != ' ' && ch != '\n' && ch != '\r' && ch != '\t') {
      compact.push_back(ch);
    }
  }

  return compact;
}

std::string extract_operation(const std::string& request) {
  const std::string compact = compact_jsonish(request);
  const std::string prefix = "{\"op\":\"";
  if (compact.compare(0, prefix.size(), prefix) != 0) return "unknown";
  const std::size_t end = compact.find('"', prefix.size());
  if (end == std::string::npos || end == prefix.size()) return "unknown";
  const std::string operation = compact.substr(prefix.size(), end - prefix.size());

  if (operation == "enrollment_status" ||
      operation == "enrollment_capture" ||
      operation == "enrollment_capture_preview" ||
      operation == "enrollment_cancel" ||
      operation == "enrollment_commit" ||
      operation == "enrollment_start" ||
      operation == "detector_status" ||
      operation == "template_status" ||
      operation == "camera_status" ||
      operation == "lockscreen_policy" ||
      operation == "lockscreen_password_started" ||
      operation == "lockscreen_cancel" ||
      operation == "lockscreen_start" ||
      operation == "auth" ||
      operation == "ping") {
    return operation;
  }
  return "unknown";
}

bool dev_auth_enabled() {
  const char* value = std::getenv("FACE_UNLOCK_DEV_ALLOW");

  return value != nullptr && std::string(value) == "1";
}

std::string detections_json(const face_unlock::DetectorResult& result) {
  std::ostringstream stream;
  stream << "[";

  for (std::size_t index = 0; index < result.boxes.size(); ++index) {
    if (index > 0) {
      stream << ",";
    }

    const face_unlock::DetectionBox& box = result.boxes[index];
    stream << "{\"x\":" << box.x
           << ",\"y\":" << box.y
           << ",\"w\":" << box.w
           << ",\"h\":" << box.h
           << ",\"score\":" << box.score
           << ",\"landmarks\":[";

    for (std::size_t landmark_index = 0;
         landmark_index < box.landmarks.size();
         ++landmark_index) {
      if (landmark_index > 0) {
        stream << ",";
      }

      const cv::Point2f& point = box.landmarks[landmark_index];
      stream << "{\"x\":" << point.x
             << ",\"y\":" << point.y << "}";
    }

    stream << "]}";
  }

  stream << "]";
  return stream.str();
}

std::string detector_json_fields(
  face_unlock::CameraLeaseManager* frame_store,
  face_unlock::FaceDetector* detector
) {
  if (detector == nullptr) {
    return std::string(",\"detector\":\"") +
      g_detector_backend +
      "\",\"detector_status\":\"unavailable\",\"faces_detected\":0,\"detector_ms\":0,\"detections\":[]";
  }

  if (frame_store == nullptr) {
    return std::string(",\"detector\":\"") +
      detector->backend_name() +
      "\",\"detector_status\":\"ready\",\"faces_detected\":0,\"detector_ms\":0,\"detections\":[]";
  }

  cv::Mat snapshot;
  unsigned long long frames_total = 0;

  if (!frame_store->snapshot(snapshot, frames_total)) {
    return std::string(",\"detector\":\"") +
      detector->backend_name() +
      "\",\"detector_status\":\"ready\",\"faces_detected\":0,\"detector_ms\":0,\"detections\":[]";
  }

  const auto start_time = std::chrono::steady_clock::now();
  face_unlock::DetectorResult result;

  try {
    result = detector->detect(snapshot);
  } catch (const std::exception& error) {
    std::cerr << "detector_inference_error: " << error.what() << '\n';

    return std::string(",\"detector\":\"") +
      detector->backend_name() +
      "\",\"detector_status\":\"error\",\"faces_detected\":0,\"detector_ms\":0,\"detections\":[]";
  }

  const auto end_time = std::chrono::steady_clock::now();

  const double detector_ms =
    static_cast<double>(
      std::chrono::duration_cast<std::chrono::microseconds>(
        end_time - start_time
      ).count()
    ) / 1000.0;

  return std::string(",\"detector\":\"") +
    result.backend +
    "\",\"detector_status\":\"ready\",\"faces_detected\":" +
    std::to_string(result.boxes.size()) +
    ",\"detector_ms\":" +
    std::to_string(detector_ms) +
    ",\"detections\":" +
    detections_json(result);
}

std::string enrollment_response(
  const std::string& operation,
  EnrollmentControllerHandle* controller
) {
#ifndef FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT
  (void)controller;
  return "{\"status\":\"fail\",\"op\":\"" + operation +
    "\",\"reason\":\"native_enrollment_unavailable\"}\n";
#else
  if (controller == nullptr) {
    return "{\"status\":\"fail\",\"op\":\"" + operation +
      "\",\"reason\":\"enrollment_controller_unavailable\"}\n";
  }

  face_unlock::EnrollmentOperationResult result;
  if (operation == "enrollment_start") {
    result = controller->start();
  } else if (operation == "enrollment_capture" || operation == "enrollment_capture_preview") {
    result = controller->capture(operation == "enrollment_capture_preview");
  } else if (operation == "enrollment_cancel") {
    result = controller->cancel();
  } else if (operation == "enrollment_commit") {
    result = controller->commit();
  } else {
    result = controller->status();
  }

  std::ostringstream missing;
  missing << "[";
  for (std::size_t index = 0;
       index < result.enrollment.missing_poses.size();
       ++index) {
    if (index > 0) missing << ",";
    missing << "\"" << face_unlock::pose_slot_name(
      result.enrollment.missing_poses[index]
    ) << "\"";
  }
  missing << "]";

  std::ostringstream response;
  response << "{\"status\":\"" << (result.ok ? "ok" : "fail")
           << "\",\"op\":\"" << operation
           << "\",\"reason\":\"" << result.reason
           << "\",\"enrollment_state\":\""
           << face_unlock::enrollment_state_name(result.enrollment.state)
           << "\",\"progress_percent\":"
           << result.enrollment.progress_percent
           << ",\"camera_released\":" << (result.camera_released ? "true" : "false")
           << ",\"accepted_samples\":"
           << result.enrollment.accepted_samples
           << ",\"validation_progress_percent\":"
           << result.enrollment.validation_progress_percent
           << ",\"validation_samples\":"
           << result.enrollment.validation_samples
           << ",\"last_validation_similarity\":"
           << result.enrollment.last_validation_similarity
           << ",\"lowest_validation_similarity\":"
           << result.enrollment.lowest_validation_similarity
           << ",\"minimum_validation_similarity\":"
           << result.enrollment.minimum_validation_similarity
           << ",\"missing_poses\":" << missing.str()
           << ",\"sample_accepted\":"
           << (result.sample_accepted ? "true" : "false")
           << ",\"pose\":\"" << face_unlock::pose_slot_name(result.pose)
           << "\",\"pose_yaw\":" << result.pose_yaw
           << ",\"pose_pitch\":" << result.pose_pitch
           << ",\"pose_pitch_baseline\":" << result.pose_pitch_baseline
           << ",\"pose_pitch_delta\":" << result.pose_pitch_delta
           << ",\"faces_detected\":" << result.faces_detected
           << ",\"detector_ms\":" << result.detector_ms
           << ",\"embedding_ms\":" << result.embedding_ms
           << ",\"quality_reason\":\"" << result.quality.reason
           << "\",\"mean_luma\":" << result.quality.mean_luma
           << ",\"sharpness\":" << result.quality.laplacian_variance
           << ",\"face_area_ratio\":" << result.quality.face_area_ratio
           << ",\"key_created\":"
           << (result.key_created ? "true" : "false");
  if (!result.preview_rgb_base64.empty() &&
      (result.enrollment.state == face_unlock::EnrollmentState::Collecting ||
       result.enrollment.state == face_unlock::EnrollmentState::Validating)) {
    response << ",\"preview_format\":\"rgb888\",\"preview_width\":" << result.preview_width
             << ",\"preview_height\":" << result.preview_height
             << ",\"preview_rgb_base64\":\"" << result.preview_rgb_base64 << "\"";
  }
  response << "}\n";
  return response.str();
#endif
}

std::string build_response_for_request(
  const std::string& request,
  face_unlock::CameraLeaseManager* frame_store,
  AuthState* auth_state,
  face_unlock::FaceDetector* detector,
  EnrollmentControllerHandle* enrollment_controller,
  AuthenticationControllerHandle* authentication_controller,
  bool authentication_enabled
) {
  const std::string op = extract_operation(request);
  const CameraStatus camera_status = get_camera_status(frame_store);
  const std::string camera_fields = camera_status_json_fields(camera_status);
  const std::string template_fields = template_json_fields();
  const std::string enrollment_fields = enrollment_json_fields();
  const std::string key_fields = key_json_fields();

  if (op == "enrollment_start" ||
      op == "enrollment_capture" ||
      op == "enrollment_capture_preview" ||
      op == "enrollment_status" ||
      op == "enrollment_cancel" ||
      op == "enrollment_commit") {
    return enrollment_response(op, enrollment_controller);
  }

  if (op == "ping") {
    return "{\"status\":\"ok\",\"op\":\"ping\",\"reason\":\"daemon_alive\""
      + camera_fields + template_fields + enrollment_fields + key_fields + "}\n";
  }

  if (op == "detector_status") {
    return "{\"status\":\"ok\",\"op\":\"detector_status\""
      + camera_fields
      + detector_json_fields(frame_store, detector)
      + "}\n";
  }

  if (op == "template_status") {
    return "{\"status\":\"ok\",\"op\":\"template_status\""
      + camera_fields
      + template_fields
      + enrollment_fields
      + key_fields
      + template_decrypt_json_fields()
      + "}\n";
  }

  if (op == "camera_status") {
    return "{\"status\":\"ok\",\"op\":\"camera_status\""
      + camera_fields + template_fields + enrollment_fields + key_fields + "}\n";
  }

  if (op == "lockscreen_policy") {
    const face_unlock::LockScreenPolicy policy;
    return "{\"status\":\"ok\",\"op\":\"lockscreen_policy\""
      ",\"protocol_version\":1"
      ",\"maximum_candidates\":" + std::to_string(policy.maximum_candidates)
      + ",\"deadline_ms\":" + std::to_string(policy.deadline_ms)
      + ",\"illumination_settle_ms\":"
      + std::to_string(policy.illumination_settle_ms)
      + ",\"low_light_luma_threshold\":"
      + std::to_string(policy.low_light_luma_threshold)
      + ",\"low_quality_counts_as_candidate\":false"
      + ",\"illumination_owner\":\"lock_screen\""
      + ",\"password_fallback\":true"
      + ",\"failed_attempt_cooldown_ms\":0"
      + ",\"maximum_scan_attempts\":3"
      + ",\"password_required_after_scan_batch\":true"
      + ",\"presentation_check_required\":true"
      + ",\"presentation_check_status\":\"experimental_not_validated\""
      + ",\"authentication_enabled\":"
      + std::string(authentication_enabled ? "true" : "false")
      + ",\"implementation_status\":\"experimental_not_validated\""
      + ",\"lockscreen_rendering\":false,\"illumination_implemented\":false"
      + "}\n";
  }

  if (op == "lockscreen_start") {
    if (frame_store == nullptr) {
      return "{\"status\":\"fail\",\"op\":\"lockscreen_start\""
        ",\"reason\":\"camera_manager_unavailable\"}\n";
    }
    const face_unlock::CameraLeaseStartResult result = frame_store->start();
    const std::string fresh_camera_fields =
      camera_status_json_fields(get_camera_status(frame_store));
    return "{\"status\":\"" +
      std::string(result.accepted ? "ok" : "fail") +
      "\",\"op\":\"lockscreen_start\""
      + ",\"reason\":\"" + result.reason + "\""
      + ",\"implementation_status\":\"camera_lease_only\""
      + ",\"camera_open_timeout_ms\":" +
        std::to_string(frame_store->policy().open_timeout_ms)
      + ",\"camera_first_frame_timeout_ms\":" +
        std::to_string(frame_store->policy().first_frame_timeout_ms)
      + ",\"recognition_window_ms\":" +
        std::to_string(frame_store->policy().active_duration_ms)
      + fresh_camera_fields + "}\n";
  }

  if (op == "lockscreen_cancel" ||
      op == "lockscreen_password_started") {
    if (frame_store == nullptr) {
      return "{\"status\":\"fail\",\"op\":\"" + op +
        "\",\"reason\":\"camera_manager_unavailable\"}\n";
    }
    const std::string release_reason =
      op == "lockscreen_password_started" ?
        "password_started" : "lockscreen_cancelled";
    const face_unlock::CameraLeaseStopResult result =
      frame_store->stop(release_reason);
    // Password input is not password success. Never reset the scan reservation.
    const std::string fresh_camera_fields =
      camera_status_json_fields(get_camera_status(frame_store));
    return "{\"status\":\"" +
      std::string(result.released ? "ok" : "fail") +
      "\",\"op\":\"" + op + "\""
      + ",\"reason\":\"" + result.reason + "\""
      + ",\"released\":" +
        std::string(result.released ? "true" : "false")
      + fresh_camera_fields + "}\n";
  }

  if (op == "auth") {
    // Best-effort presentation only. No status-file failure changes auth policy.
    (void)face_unlock::publish_scan_status(get_socket_path(),
      face_unlock::ScanDisplayState::Password, 30000);
    if (auth_state == nullptr) {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"auth_state_unavailable\""
        + camera_fields + template_fields + enrollment_fields + key_fields + "}\n";
    }

    if (dev_auth_enabled() && camera_status.state == "ready") {
      auth_state->reset();

      return "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"dev_allow_camera_ready\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + ",\"auth_attempts_failed\":0"
        + ",\"auth_attempts_remaining\":" + std::to_string(auth_state->remaining())
        + "}\n";
    }

    if (dev_auth_enabled() && auth_state->too_many_attempts()) {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"too_many_attempts\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + ",\"auth_attempts_failed\":" + std::to_string(auth_state->failed_count())
        + ",\"auth_attempts_remaining\":0"
        + ",\"retry_after_ms\":" + std::to_string(auth_state->retry_after_ms())
        + "}\n";
    }

    if (dev_auth_enabled() && camera_status.state != "ready") {
      const int attempts_remaining = auth_state->record_failure_and_remaining();
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"camera_not_ready\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + ",\"auth_attempts_failed\":" + std::to_string(auth_state->failed_count())
        + ",\"auth_attempts_remaining\":" + std::to_string(attempts_remaining)
        + "}\n";
    }

    const std::string password_fields =
      ",\"auth_attempts_failed\":0,\"auth_attempts_remaining\":0,\"password_required\":true";
    if (!authentication_enabled) {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"authentication_disabled\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + password_fields
        + "}\n";
    }

    if (authentication_controller == nullptr) {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"authentication_controller_unavailable\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + password_fields
        + "}\n";
    }

    if (!template_file_exists()) {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"template_missing\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + password_fields
        + "}\n";
    }

    const std::string decryptability = decryptability_status_value();

    if (decryptability == "not_possible_discarded_key") {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"template_not_decryptable\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + password_fields
        + "}\n";
    }

    if (decryptability == "key_missing") {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"key_missing\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + password_fields
        + "}\n";
    }

    const std::string decrypt_status = template_decrypt_status_value();

    if (decrypt_status != "ok") {
      return "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"template_decrypt_failed\""
        + camera_fields
        + template_fields + enrollment_fields + key_fields
        + template_decrypt_json_fields()
        + password_fields
        + "}\n";
    }

    (void)face_unlock::publish_scan_status(get_socket_path(),
      face_unlock::ScanDisplayState::Scanning, 4000);
    const face_unlock::AuthenticationResult result =
      authentication_controller->authenticate();
    const bool attempt_consumed = result.attempts_used > 0;

    const auto display_state = face_unlock::scan_result_state(result.authenticated,
      result.camera_released, result.reason, 0);
    (void)face_unlock::publish_scan_status(get_socket_path(), display_state,
      display_state == face_unlock::ScanDisplayState::Recognized ? 1000 : 30000);

    std::ostringstream response;
    response << "{\"status\":\""
             << (result.authenticated ? "ok" : "fail")
             << "\",\"op\":\"auth\",\"reason\":\"" << result.reason
             << "\""
             << camera_status_json_fields(get_camera_status(frame_store))
             << template_fields << enrollment_fields << key_fields
             << template_decrypt_json_fields()
             << ",\"camera_released\":"
             << (result.camera_released ? "true" : "false")
             << ",\"qualified_candidates\":" << result.qualified_candidates
             << ",\"matched_candidates\":" << result.matched_candidates
             << ",\"best_similarity\":" << result.best_similarity
             << ",\"authentication_ms\":" << result.total_ms
             << ",\"attempt_consumed\":"
             << (attempt_consumed ? "true" : "false")
             << ",\"scan_attempts_used\":" << result.attempts_used
             << ",\"last_scan_reason\":\"" << result.last_scan_reason << "\""
             << ",\"auth_attempts_failed\":" << (result.authenticated ? 0 : result.attempts_used)
             << ",\"auth_attempts_remaining\":0"
             << ",\"password_required\":" << (result.authenticated ? "false" : "true")
             << "}\n";
    return response.str();
  }

  return "{\"status\":\"fail\",\"op\":\"unknown\",\"reason\":\"unknown_operation\""
    + camera_fields + template_fields + enrollment_fields + key_fields + "}\n";
}

void handle_client(
  int client_fd,
  face_unlock::CameraLeaseManager* frame_store,
  AuthState* auth_state,
  face_unlock::FaceDetector* detector,
  EnrollmentControllerHandle* enrollment_controller,
  AuthenticationControllerHandle* authentication_controller,
  bool authentication_enabled
) {
  ucred credentials {};

  if (!get_peer_credentials(client_fd, credentials)) {
    write_json_response(
      client_fd,
      "{\"status\":\"fail\",\"reason\":\"peer_credentials_unavailable\"}\n"
    );
    ::close(client_fd);
    return;
  }

  std::cout << "peer_credentials:"
            << " pid=" << credentials.pid
            << " uid=" << credentials.uid
            << " gid=" << credentials.gid
            << '\n';

  std::string request;
  std::string request_failure;
  if (!read_client_request(client_fd, request, request_failure)) {
    std::cout << "client_request_status: " << request_failure << '\n';
    write_json_response(
      client_fd,
      "{\"status\":\"fail\",\"reason\":\"" + request_failure + "\"}\n"
    );
    ::close(client_fd);
    return;
  }
  std::cout << "client_request_status: complete\n";

  const std::string operation = extract_operation(request);
  const std::string policy = peer_policy_decision(credentials, operation);

  std::cout << "client_operation: " << operation << '\n';
  std::cout << "peer_policy: " << policy << '\n';

  if (!peer_is_allowed_for_operation(credentials, operation)) {
    std::cout << "peer_status: rejected" << '\n';
    write_json_response(
      client_fd,
      "{\"status\":\"fail\",\"reason\":\"peer_not_allowed\"}\n"
    );
    ::close(client_fd);
    return;
  }

  std::cout << "peer_status: allowed" << '\n';

  if (operation == "auth" && authentication_enabled && !dev_auth_enabled() &&
      !face_unlock::claim_auth_session(
        std::filesystem::path(get_socket_path()).parent_path().string(), credentials.pid)) {
    (void)face_unlock::publish_scan_status(get_socket_path(), face_unlock::ScanDisplayState::Password, 30000);
    write_json_response(client_fd,
      "{\"status\":\"fail\",\"op\":\"auth\",\"reason\":\"password_required\","
      "\"password_required\":true,\"auth_attempts_remaining\":0}\n");
    ::close(client_fd);
    return;
  }

  write_json_response(
    client_fd,
    build_response_for_request(
      request,
      frame_store,
      auth_state,
      detector,
      enrollment_controller,
      authentication_controller,
      authentication_enabled
    )
  );

  ::close(client_fd);
}

bool run_socket_server(
  face_unlock::CameraLeaseManager* frame_store,
  AuthState* auth_state,
  face_unlock::FaceDetector* detector,
  EnrollmentControllerHandle* enrollment_controller,
  AuthenticationControllerHandle* authentication_controller,
  bool authentication_enabled
) {
  const std::string socket_path = get_socket_path();

  std::cout << "socket_path: " << socket_path << '\n';

  const int server_fd = create_server_socket(socket_path);

  if (server_fd < 0) {
    std::cout << "socket_status: error\n";
    return false;
  }

  std::cout << "socket_status: listening\n";
  std::cout << "socket_mode: 0600\n";
  std::cout << "server_status: started\n";
  std::cout << "stop_hint: press Ctrl+C to stop\n";

  while (g_running) {
    pollfd pfd {};
    pfd.fd = server_fd;
    pfd.events = POLLIN;

    const int poll_result = ::poll(&pfd, 1, 250);

    if (poll_result < 0) {
      if (errno == EINTR) {
        continue;
      }

      std::cerr << "poll_warning: " << std::strerror(errno) << '\n';
      continue;
    }

    if (poll_result == 0) {
      continue;
    }

    if ((pfd.revents & POLLIN) == 0) {
      continue;
    }

    const int client_fd = ::accept4(server_fd, nullptr, nullptr, SOCK_CLOEXEC);

    if (client_fd < 0) {
      if (errno == EINTR) {
        continue;
      }

      std::cerr << "accept_warning: " << std::strerror(errno) << '\n';
      continue;
    }

    handle_client(
      client_fd,
      frame_store,
      auth_state,
      detector,
      enrollment_controller,
      authentication_controller,
      authentication_enabled
    );
  }

  std::cout << "server_status: stopping\n";

  ::close(server_fd);
  ::unlink(socket_path.c_str());

  return true;
}

bool run_model_test(const std::string& model_path) {
#ifndef FACE_UNLOCK_WITH_TORCH
  (void)model_path;
  std::cout << "torch_status: disabled\n";
  std::cout << "status: torch_not_enabled\n";
  return false;
#else
  try {
    std::cout << "torch_status: enabled\n";
    std::cout << "model_path: " << model_path << "\n";

    torch::jit::script::Module module = torch::jit::load(model_path);
    module.eval();

    torch::NoGradGuard no_grad;

    torch::Tensor input = torch::zeros({1, 3, 112, 112});
    std::vector<torch::jit::IValue> inputs;
    inputs.push_back(input);

    torch::jit::IValue output_value = module.forward(inputs);

    if (!output_value.isTensor()) {
      std::cout << "model_output_status: not_tensor\n";
      return false;
    }

    torch::Tensor output = output_value.toTensor();

    std::cout << "model_load_status: ok\n";
    std::cout << "model_forward_status: ok\n";
    std::cout << "model_output_sizes: " << output.sizes() << "\n";
    std::cout << "status: ok\n";

    return true;
  } catch (const std::exception& e) {
    std::cout << "model_load_status: failed\n";
    std::cout << "error: " << e.what() << "\n";
    std::cout << "status: model_error\n";
    return false;
  }
#endif
}

bool run_daemon_mode(
  int camera_index,
  const AppConfig& config,
  face_unlock::FaceDetector* detector,
  FaceEmbedderHandle* embedder
) {
  std::cout << "daemon_status: starting" << '\n';

  face_unlock::CameraLeaseManager frame_store(camera_index);
  AuthState auth_state(config.max_auth_attempts);
  std::cout << "camera_mode: on_demand" << '\n';

  EnrollmentControllerHandle* enrollment_controller = nullptr;
#if defined(FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT) || \
    defined(FACE_UNLOCK_HAVE_NATIVE_AUTHENTICATION)
  const face_unlock::ProfileStoragePaths storage_paths{
    get_default_template_path(),
    get_default_key_path(),
    get_default_enrollment_manifest_path(),
  };
#endif

#ifdef FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT
  face_unlock::EnrollmentController native_enrollment(
    &frame_store,
    detector,
    embedder,
    storage_paths
  );
  enrollment_controller = &native_enrollment;
#else
  (void)embedder;
#endif

  AuthenticationControllerHandle* authentication_controller = nullptr;
#ifdef FACE_UNLOCK_HAVE_NATIVE_AUTHENTICATION
  std::unique_ptr<face_unlock::CpuPresentationVerifier> presentation_verifier;
  std::unique_ptr<face_unlock::AuthenticationController> native_authentication;
  if (config.authentication_enabled) {
    if (!config.presentation_model_path.empty()) {
      try {
        presentation_verifier = std::make_unique<face_unlock::CpuPresentationVerifier>(config.presentation_model_path);
        std::cout << "presentation_classifier: experimental_not_validated\n";
      } catch (const std::exception&) {
        std::cerr << "presentation_classifier: unavailable_auth_will_fail_closed\n";
      }
    }
    face_unlock::AuthenticationPolicy policy;
    policy.cosine_threshold = config.authentication_threshold;
    policy.required_matches = config.authentication_required_matches;
    policy.total_timeout_ms = config.authentication_timeout_ms;
    policy.capture_window_ms = std::max(
      500,
      config.authentication_timeout_ms - policy.camera_release_timeout_ms
    );
    native_authentication =
      std::make_unique<face_unlock::AuthenticationController>(
        &frame_store,
        detector,
        embedder,
        [storage_paths]() {
          return face_unlock::load_encrypted_face_profile(storage_paths);
        },
        policy,
        face_unlock::FrameQualityPolicy{},
        presentation_verifier.get(),
        [](int attempt, const std::string& reason) {
          auto display = attempt == 1 ? face_unlock::ScanDisplayState::ScanningOne :
            attempt == 2 ? face_unlock::ScanDisplayState::ScanningTwo : face_unlock::ScanDisplayState::ScanningThree;
          if (reason == "low_light" || reason == "clipped_shadows") display = face_unlock::ScanDisplayState::LowLight;
          if (reason == "overexposed" || reason == "clipped_highlights") display = face_unlock::ScanDisplayState::Overexposed;
          (void)face_unlock::publish_scan_status(get_socket_path(), display, 4000);
        }
      );
    authentication_controller = native_authentication.get();
  }
#endif

  const bool server_ok = run_socket_server(
    &frame_store,
    &auth_state,
    detector,
    enrollment_controller,
    authentication_controller,
    config.authentication_enabled
  );
  (void)frame_store.stop("daemon_shutdown");

  std::cout << "daemon_status: stopped" << '\n';
  return server_ok;
}

}  // namespace

int main(int argc, char** argv) {
  const rlimit no_core{0, 0};
  // RLIMIT_CORE alone is ignored by piped crash collectors on Linux.
  if (::setrlimit(RLIMIT_CORE, &no_core) != 0 ||
      ::prctl(PR_SET_DUMPABLE, 0L, 0L, 0L, 0L) != 0 ||
      ::prctl(PR_GET_DUMPABLE, 0L, 0L, 0L, 0L) != 0) {
    std::cerr << "privacy_error: cannot disable core dumps\n";
    return 1;
  }
  std::signal(SIGINT, handle_signal);
  std::signal(SIGTERM, handle_signal);

  const Options options = parse_options(argc, argv);
  const AppConfig config = load_app_config();
  cv::setNumThreads(std::min(config.cpu_threads, std::max(1, cv::getNumberOfCPUs())));
  const int camera_index =
    options.camera_index_set ? options.camera_index : config.camera_index;
  const std::string detector_backend =
    options.detector_backend_set ? options.detector_backend : config.detector_backend;
  const std::string detector_model_path = options.detector_model_path_set
    ? options.detector_model_path
    : config.detector_model_path;
  const std::string recognizer_model_path = options.recognizer_model_path_set
    ? options.recognizer_model_path
    : config.recognizer_model_path;

  std::unique_ptr<face_unlock::FaceDetector> detector;

  try {
    detector = face_unlock::create_detector(
      detector_backend,
      detector_model_path
    );
    if (detector_backend == "yunet") {
      // Build the DNN execution graph before a user waits at the camera.
      (void)detector->detect(cv::Mat::zeros(480, 640, CV_8UC3));
    }
  } catch (const std::exception& e) {
    std::cerr << "detector_backend_error: " << e.what() << '\n';
    std::cerr << "supported_detector_backends:";

    for (const std::string& backend : face_unlock::supported_detector_backends()) {
      std::cerr << " " << backend;
    }

    std::cerr << '\n';
    return 6;
  }

  g_detector_backend = detector_backend;

#ifdef FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT
  std::unique_ptr<face_unlock::SFaceEmbedder> embedder;
  if (!recognizer_model_path.empty()) {
    try {
      embedder = std::make_unique<face_unlock::SFaceEmbedder>(
        recognizer_model_path
      );
      (void)embedder->embed_aligned(cv::Mat::zeros(112, 112, CV_8UC3));
    } catch (const std::exception& error) {
      std::cerr << "recognizer_model_error: " << error.what() << '\n';
      return 7;
    }
  }
#else
  if (!recognizer_model_path.empty()) {
    std::cerr << "recognizer_model_error: native enrollment unavailable\n";
    return 7;
  }
  std::unique_ptr<FaceEmbedderHandle> embedder;
#endif

  const uid_t uid = getuid();
  const std::string runtime_dir = get_runtime_dir();
  const std::string socket_path = get_socket_path();

  std::cout << "face-unlockd prototype" << '\n';
  std::cout << "version: " << FACE_UNLOCK_VERSION << '\n';
  std::cout << "opencv_threads: " << cv::getNumThreads() << '\n';
  std::cout << "uid: " << uid << '\n';
  std::cout << "runtime_dir: " << runtime_dir << '\n';
  std::cout << "planned_socket: " << socket_path << '\n';
  std::cout << "config_path: " << (config.path.empty() ? "none" : config.path) << '\n';
  std::cout << "config_loaded: " << (config.loaded ? "true" : "false") << '\n';
  std::cout << "effective_camera_index: " << camera_index << '\n';
  std::cout << "detector_backend: " << detector_backend << '\n';
  std::cout << "detector_model_path: "
            << (detector_model_path.empty() ? "none" : detector_model_path)
            << '\n';
  std::cout << "recognizer_model_path: "
            << (recognizer_model_path.empty() ? "none" : recognizer_model_path)
            << '\n';
  std::cout << "native_enrollment_available: "
#ifdef FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT
            << "true"
#else
            << "false"
#endif
            << '\n';
  std::cout << "max_auth_attempts: " << config.max_auth_attempts << '\n';
  std::cout << "authentication_enabled: "
            << (config.authentication_enabled ? "true" : "false") << '\n';
  std::cout << "authentication_threshold: "
            << config.authentication_threshold << '\n';
  std::cout << "authentication_timeout_ms: "
            << config.authentication_timeout_ms << '\n';
  std::cout << "authentication_required_matches: "
            << config.authentication_required_matches << '\n';
  std::cout << "dev_auth_enabled: " << (dev_auth_enabled() ? "true" : "false") << '\n';
  std::cout << "root_auth_peer_enabled: " << (root_auth_peer_enabled() ? "true" : "false") << '\n';

  if (options.model_test) {
    std::cout << "mode: model_test" << '\n';

    const bool ok = run_model_test(options.model_path);

    return ok ? 0 : 5;
  }

  if (options.serve) {
    std::cout << "mode: serve" << '\n';

    AuthState auth_state(config.max_auth_attempts);
    const bool ok = run_socket_server(
      nullptr,
      &auth_state,
      detector.get(),
      nullptr,
      nullptr,
      false
    );

    if (!ok) {
      std::cout << "status: socket_error" << '\n';
      return 3;
    }

    std::cout << "status: ok" << '\n';
    return 0;
  }

  if (options.daemon) {
    std::cout << "mode: daemon" << '\n';

    const bool ok = run_daemon_mode(
      camera_index,
      config,
      detector.get(),
      embedder.get()
    );

    if (!ok) {
      std::cout << "status: daemon_error" << '\n';
      return 4;
    }

    std::cout << "status: ok" << '\n';
    return 0;
  }

  std::cout << "mode: " << (options.loop ? "loop" : "one_shot") << '\n';

  cv::VideoCapture camera;

  if (!open_camera(camera, camera_index)) {
    std::cout << "status: camera_error" << '\n';
    return 2;
  }

  const bool ok = options.loop ? run_loop(camera) : run_one_shot(camera);

  camera.release();

  if (!ok) {
    std::cout << "status: camera_error" << '\n';
    return 2;
  }

  std::cout << "status: ok" << '\n';
  return 0;
}
