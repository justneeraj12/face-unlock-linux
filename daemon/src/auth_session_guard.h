#pragma once
#include <string>
#include <sys/types.h>

namespace face_unlock {
// One scan batch per caller process lifetime. A failed batch leaves password-only
// for that locker, even across fresh PAM handles and daemon restarts. No timer or
// untrusted "password started/succeeded" IPC message can reopen it.
bool claim_auth_session(const std::string& runtime_directory, pid_t peer_pid);
}  // namespace face_unlock
