#include "scan_status.h"
#include <cstdlib>
#include <iostream>
#include <unistd.h>

int main() {
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  const std::string directory = runtime && *runtime ? runtime :
    "/run/user/" + std::to_string(::getuid());
  std::cout << face_unlock::read_scan_status(directory) << '\n';
}
