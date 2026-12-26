#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

// Runs the configured fingerprint unlock command for one user, with its standard output piped back.
// The command verifies that user's finger with root's help and, on a match, unlocks and activates
// the session they already have; it reports progress one word per line (ready, retry, no-match,
// exhausted, unavailable, matched). The greeter polls fd() and reads the lines.
class FingerprintHelper {
public:
  FingerprintHelper() = default;
  ~FingerprintHelper();

  FingerprintHelper(const FingerprintHelper&) = delete;
  FingerprintHelper& operator=(const FingerprintHelper&) = delete;

  // `command user`, through /bin/sh. Stops a run for another user first.
  bool start(const std::string& command, const std::string& user);
  // Ends the run (its process group gets SIGTERM, then SIGKILL if it lingers).
  void stop();

  [[nodiscard]] bool running() const noexcept { return m_pid > 0; }
  [[nodiscard]] int fd() const noexcept { return m_fd; }
  [[nodiscard]] const std::string& user() const noexcept { return m_user; }

  // Whatever complete lines are available. At end of output the process is reaped and fd() is -1.
  std::vector<std::string> readLines();

private:
  void closePipe();

  pid_t m_pid = -1;
  int m_fd = -1;
  std::string m_user;
  std::string m_buffer;
};
