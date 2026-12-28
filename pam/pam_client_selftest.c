#include "pam_face_unlock.c"

#include <assert.h>
#include <security/pam_appl.h>
#include <sys/wait.h>

static const char success[] =
  "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\","
  "\"camera_released\":true,\"authentication_ms\":42.5}\n";

static int conversation(int count, const struct pam_message **messages,
                        struct pam_response **response, void *data) {
  (void)count; (void)messages; (void)response; (void)data;
  return PAM_CONV_ERR;
}

static void test_transport(pam_handle_t *pamh) {
  int sockets[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  assert(verify_daemon_peer(sockets[0], getuid()));
  assert(!verify_daemon_peer(sockets[0], getuid() + 1));
  assert(set_nonblocking(sockets[0]) == 0);
  const pid_t child = fork();
  assert(child >= 0);
  if (child == 0) {
    close(sockets[0]);
    for (size_t offset = 0; offset < sizeof(success) - 1; ++offset) {
      if (send(sockets[1], success + offset, 1, MSG_NOSIGNAL) != 1) _exit(1);
      usleep(1000);
    }
    close(sockets[1]);
    _exit(0);
  }
  close(sockets[1]);
  assert(read_auth_response(pamh, sockets[0], monotonic_ms() + 2000, 0) == PAM_SUCCESS);
  close(sockets[0]);
  int status;
  assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);

  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  assert(set_nonblocking(sockets[0]) == 0);
  const long long started = monotonic_ms();
  assert(read_auth_response(pamh, sockets[0], started + 50, 0) == PAM_AUTH_ERR);
  assert(monotonic_ms() - started < 500);
  close(sockets[0]); close(sockets[1]);
}

int main(void) {
  const struct pam_conv conv = {conversation, NULL};
  struct passwd entry;
  struct passwd *resolved = NULL;
  char buffer[16384];
  assert(getpwuid_r(getuid(), &entry, buffer, sizeof(buffer), &resolved) == 0 && resolved);
  pam_handle_t *pamh = NULL;
  assert(pam_start("face-unlock-selftest", entry.pw_name, &conv, &pamh) == PAM_SUCCESS);
  uid_t uid;
  assert(setenv("FACE_UNLOCK_UID", "4294967294", 1) == 0);
  assert(pam_set_item(pamh, PAM_RUSER, "face-unlock-nonexistent-user") == PAM_SUCCESS);
  assert(resolve_target_uid(pamh, 0, &uid) == 0 && uid == getuid());
  assert(pam_set_item(pamh, PAM_USER, "face-unlock-nonexistent-user") == PAM_SUCCESS);
  assert(resolve_target_uid(pamh, 0, &uid) != 0);
  assert(pam_set_item(pamh, PAM_USER, entry.pw_name) == PAM_SUCCESS);

  assert(auth_response_succeeded(success));
  const char *invalid[] = {
    "{\"status\":\"ok\",\"op\":\"auth\",\n",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"dev_allow_camera_ready\"}\n",
    "{\"status\":\"ok\",\"op\":\"ping\",\"reason\":\"matched\",\"camera_released\":true}\n",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\",\"camera_released\":false}\n",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\"}\n",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\",\"camera_released\":true,\"status\":\"fail\"}\n",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\",\"camera_released\":true}\n{}\n",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\",\"camera_released\":true}",
    "{\"status\":\"ok\",\"op\":\"auth\",\"reason\":\"matched\",\"camera_released\":true,\"ms\":01}\n",
  };
  for (size_t index = 0; index < sizeof(invalid) / sizeof(invalid[0]); ++index)
    assert(!auth_response_succeeded(invalid[index]));
  test_transport(pamh);
  assert(pam_end(pamh, PAM_SUCCESS) == PAM_SUCCESS);
  puts("pam_client_selftest_status: ok");
  return 0;
}
