#include "greeter/fingerprint_helper.h"

#include "core/log.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {
  constexpr Logger kLog("fingerprint");
  constexpr auto kStopGrace = std::chrono::milliseconds(1500);
} // namespace

FingerprintHelper::~FingerprintHelper() { stop(); }

bool FingerprintHelper::start(const std::string& command, const std::string& user) {
  if (running() && m_user == user) {
    return true;
  }
  stop();
  if (command.empty() || user.empty()) {
    return false;
  }
  int fds[2] = {-1, -1};
  if (::pipe2(fds, O_CLOEXEC) != 0) {
    kLog.warn("could not create a pipe for the fingerprint command");
    return false;
  }
  // Built before fork: the child only calls async-signal-safe functions until exec.
  const std::string script = command + " \"$1\"";
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(fds[0]);
    ::close(fds[1]);
    kLog.warn("could not start the fingerprint command");
    return false;
  }
  if (pid == 0) {
    // Its own process group, so stop() reaches whatever it starts.
    ::setpgid(0, 0);
    const int devNull = ::open("/dev/null", O_RDONLY);
    if (devNull >= 0) {
      ::dup2(devNull, STDIN_FILENO);
    }
    ::dup2(fds[1], STDOUT_FILENO);
    ::execl("/bin/sh", "sh", "-c", script.c_str(), "sh", user.c_str(), static_cast<char*>(nullptr));
    ::_exit(127);
  }
  ::setpgid(pid, pid);
  ::close(fds[1]);
  ::fcntl(fds[0], F_SETFL, ::fcntl(fds[0], F_GETFL) | O_NONBLOCK);
  m_pid = pid;
  m_fd = fds[0];
  m_user = user;
  m_buffer.clear();
  kLog.info("fingerprint unlock offered for {}", user);
  return true;
}

void FingerprintHelper::stop() {
  closePipe();
  if (m_pid > 0) {
    ::kill(-m_pid, SIGTERM);
    const auto deadline = std::chrono::steady_clock::now() + kStopGrace;
    int status = 0;
    while (::waitpid(m_pid, &status, WNOHANG) == 0) {
      if (std::chrono::steady_clock::now() >= deadline) {
        ::kill(-m_pid, SIGKILL);
        ::waitpid(m_pid, &status, 0);
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    m_pid = -1;
  }
  m_user.clear();
  m_buffer.clear();
}

std::vector<std::string> FingerprintHelper::readLines() {
  std::vector<std::string> lines;
  if (m_fd < 0) {
    return lines;
  }
  char chunk[256];
  bool ended = false;
  for (;;) {
    const ssize_t n = ::read(m_fd, chunk, sizeof(chunk));
    if (n > 0) {
      m_buffer.append(chunk, static_cast<std::size_t>(n));
      continue;
    }
    if (n < 0 && errno == EINTR) {
      continue;
    }
    ended = n == 0 || errno != EAGAIN;
    break;
  }
  std::size_t start = 0;
  for (std::size_t newline = m_buffer.find('\n'); newline != std::string::npos; newline = m_buffer.find('\n', start)) {
    lines.push_back(m_buffer.substr(start, newline - start));
    start = newline + 1;
  }
  m_buffer.erase(0, start);
  if (ended) {
    closePipe();
    if (m_pid > 0) {
      int status = 0;
      ::waitpid(m_pid, &status, 0);
      m_pid = -1;
    }
  }
  return lines;
}

void FingerprintHelper::closePipe() {
  if (m_fd >= 0) {
    ::close(m_fd);
    m_fd = -1;
  }
}
