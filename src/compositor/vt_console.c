#define _POSIX_C_SOURCE 200809L

#include "compositor/vt_console.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/kd.h>
#include <sys/ioctl.h>
#endif

static bool env_non_empty(const char* value) { return value != NULL && value[0] != '\0'; }

static bool str_equals_ci(const char* a, const char* b) {
  if (a == NULL || b == NULL) {
    return false;
  }
  while (*a != '\0' && *b != '\0') {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
      return false;
    }
    ++a;
    ++b;
  }
  return *a == '\0' && *b == '\0';
}

static bool backends_skip_vt(const char* wlr_backends) {
  if (!env_non_empty(wlr_backends)) {
    return false;
  }
  bool has_drm = false;
  bool has_non_vt = false;
  const char* cursor = wlr_backends;
  while (*cursor != '\0') {
    while (*cursor == ',' || isspace((unsigned char)*cursor)) {
      ++cursor;
    }
    if (*cursor == '\0') {
      break;
    }
    const char* end = cursor;
    while (*end != '\0' && *end != ',' && !isspace((unsigned char)*end)) {
      ++end;
    }
    const size_t len = (size_t)(end - cursor);
    if (len == 3 && strncmp(cursor, "drm", 3) == 0) {
      has_drm = true;
    } else if (
        (len == 8 && strncmp(cursor, "headless", 8) == 0)
        || (len == 7 && strncmp(cursor, "wayland", 7) == 0)
        || (len == 3 && strncmp(cursor, "x11", 3) == 0)
    ) {
      has_non_vt = true;
    }
    cursor = end;
  }
  return has_non_vt && !has_drm;
}

static bool greeter_log_uses_console(const char* greeter_log) {
  if (!env_non_empty(greeter_log)) {
    return false;
  }
  return strcmp(greeter_log, "-") == 0
      || str_equals_ci(greeter_log, "none")
      || str_equals_ci(greeter_log, "stderr")
      || str_equals_ci(greeter_log, "stdout");
}

bool vt_console_should_prepare(
    const char* wayland_display, const char* display, const char* wlr_backends, const char* greeter_log,
    const char* greetd_sock, const char* xdg_vtnr
) {
  if (env_non_empty(wayland_display) || env_non_empty(display)) {
    return false;
  }
  if (backends_skip_vt(wlr_backends)) {
    return false;
  }
  if (greeter_log_uses_console(greeter_log)) {
    return false;
  }
  return env_non_empty(greetd_sock) || env_non_empty(xdg_vtnr);
}

static bool is_indexed_name(const char* name, const char* prefix) {
  const size_t prefix_len = strlen(prefix);
  if (strncmp(name, prefix, prefix_len) != 0 || name[prefix_len] == '\0') {
    return false;
  }
  for (const char* p = name + prefix_len; *p != '\0'; ++p) {
    if (!isdigit((unsigned char)*p)) {
      return false;
    }
  }
  return true;
}

static bool has_fbdev_device(const char* sysfs_root) {
  char path[PATH_MAX];
  const int len = snprintf(path, sizeof(path), "%s/class/graphics", sysfs_root);
  if (len < 0 || (size_t)len >= sizeof(path)) {
    return false;
  }

  DIR* dir = opendir(path);
  if (dir == NULL) {
    return false;
  }
  bool found = false;
  const struct dirent* entry;
  while (!found && (entry = readdir(dir)) != NULL) {
    if (is_indexed_name(entry->d_name, "fb")) {
      found = true;
    }
  }
  closedir(dir);
  return found;
}

static bool read_first_line(const char* path, char* buf, size_t buf_size) {
  FILE* file = fopen(path, "r");
  if (file == NULL) {
    return false;
  }
  const bool ok = fgets(buf, (int)buf_size, file) != NULL;
  fclose(file);
  return ok;
}

bool vt_console_fbcon_takeover_deferred(const char* sysfs_root) {
  if (!env_non_empty(sysfs_root) || !has_fbdev_device(sysfs_root)) {
    return false;
  }

  char dir_path[PATH_MAX];
  const int dir_len = snprintf(dir_path, sizeof(dir_path), "%s/class/vtconsole", sysfs_root);
  if (dir_len < 0 || (size_t)dir_len >= sizeof(dir_path)) {
    return false;
  }

  DIR* dir = opendir(dir_path);
  if (dir == NULL) {
    return false;
  }

  bool has_bound_dummy = false;
  bool has_bound_fbcon = false;
  const struct dirent* entry;
  while ((entry = readdir(dir)) != NULL) {
    if (!is_indexed_name(entry->d_name, "vtcon")) {
      continue;
    }

    char bind_path[PATH_MAX];
    const int bind_len = snprintf(bind_path, sizeof(bind_path), "%s/%s/bind", dir_path, entry->d_name);
    if (bind_len < 0 || (size_t)bind_len >= sizeof(bind_path)) {
      continue;
    }
    char bind_buf[16] = {0};
    if (!read_first_line(bind_path, bind_buf, sizeof(bind_buf)) || bind_buf[0] != '1') {
      continue;
    }

    char name_path[PATH_MAX];
    const int name_len = snprintf(name_path, sizeof(name_path), "%s/%s/name", dir_path, entry->d_name);
    if (name_len < 0 || (size_t)name_len >= sizeof(name_path)) {
      continue;
    }
    char name_buf[128] = {0};
    if (!read_first_line(name_path, name_buf, sizeof(name_buf))) {
      continue;
    }

    if (strstr(name_buf, "frame buffer device") != NULL) {
      has_bound_fbcon = true;
    } else if (strstr(name_buf, "dummy device") != NULL) {
      has_bound_dummy = true;
    }
  }
  closedir(dir);

  return has_bound_dummy && !has_bound_fbcon;
}

static bool write_all(int fd, const char* data, size_t len) {
  size_t written = 0;
  while (written < len) {
    const ssize_t rc = write(fd, data + written, len - written);
    if (rc < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    written += (size_t)rc;
  }
  return true;
}

bool vt_console_write_clear_sequence(int fd, bool fbcon_deferred) {
  // Hide cursor, clear the VT buffer, and home cursor. When deferred fbcon
  // takeover is active, dummycon_putcs() ignores erase characters (spaces with
  // default attributes), so emit a black-on-black dot to trigger takeover
  // without painting anything visible.
  static const char kClearOnly[] = "\033[?25l\033[2J\033[H";
  static const char kClearAndTrigger[] = "\033[?25l\033[2J\033[H\033[30;40m.\033[0m";
  if (fbcon_deferred) {
    return write_all(fd, kClearAndTrigger, sizeof(kClearAndTrigger) - 1);
  }
  return write_all(fd, kClearOnly, sizeof(kClearOnly) - 1);
}

bool vt_console_write_post_takeover_clear(int fd) {
  static const char kErase[] = "\033[2J\033[H";
  return write_all(fd, kErase, sizeof(kErase) - 1);
}

#ifdef __linux__
enum {
  FBCON_TAKEOVER_POLL_ATTEMPTS = 50,
  FBCON_TAKEOVER_POLL_NSEC = 2000000L,
};

static int open_active_vt(const char* xdg_vtnr) {
  int fd = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
  if (fd >= 0) {
    return fd;
  }
  if (!env_non_empty(xdg_vtnr)) {
    return -1;
  }

  char* end = NULL;
  errno = 0;
  const long vtnr = strtol(xdg_vtnr, &end, 10);
  if (errno != 0 || end == xdg_vtnr || *end != '\0' || vtnr < 1 || vtnr > 63) {
    return -1;
  }

  char path[32];
  const int len = snprintf(path, sizeof(path), "/dev/tty%ld", vtnr);
  if (len < 0 || (size_t)len >= sizeof(path)) {
    return -1;
  }
  return open(path, O_RDWR | O_NOCTTY | O_CLOEXEC);
}

bool vt_console_prepare_for_drm(void) {
  const char* xdg_vtnr = getenv("XDG_VTNR");
  if (!vt_console_should_prepare(
          getenv("WAYLAND_DISPLAY"), getenv("DISPLAY"), getenv("WLR_BACKENDS"), getenv("NOCTALIA_GREETER_LOG"),
          getenv("GREETD_SOCK"), xdg_vtnr
      )) {
    return true;
  }

  const int fd = open_active_vt(xdg_vtnr);
  if (fd < 0) {
    return true;
  }

  int mode = 0;
  if (ioctl(fd, KDGETMODE, &mode) != 0) {
    close(fd);
    return true;
  }
  if (mode != KD_TEXT) {
    close(fd);
    return false;
  }

  const bool deferred = vt_console_fbcon_takeover_deferred("/sys");
  if (vt_console_write_clear_sequence(fd, deferred) && deferred) {
    // fbcon_output_notifier() schedules fbcon_deferred_takeover_work
    // asynchronously; wait briefly for fbcon to bind and clear fbdev before
    // wlroots switches the VT to KD_GRAPHICS and takes DRM master.
    const struct timespec delay = {.tv_sec = 0, .tv_nsec = FBCON_TAKEOVER_POLL_NSEC};
    for (int i = 0; i < FBCON_TAKEOVER_POLL_ATTEMPTS; ++i) {
      if (!vt_console_fbcon_takeover_deferred("/sys")) {
        break;
      }
      nanosleep(&delay, NULL);
    }
    vt_console_write_post_takeover_clear(fd);
  }

  close(fd);
  return true;
}
#else
bool vt_console_prepare_for_drm(void) { return true; }
#endif
