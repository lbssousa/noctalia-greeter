#define _POSIX_C_SOURCE 200809L

#include "compositor/vt_console.h"

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool expect(const char* name, bool condition) {
  if (!condition) {
    fprintf(stderr, "FAIL: %s\n", name);
  }
  return condition;
}

static bool write_text_file(const char* path, const char* content) {
  FILE* file = fopen(path, "w");
  if (file == NULL) {
    return false;
  }
  const bool ok = fputs(content, file) != EOF && fclose(file) == 0;
  return ok;
}

static bool create_dir(const char* path) { return mkdir(path, 0700) == 0; }

static bool test_should_prepare(void) {
  bool passed = true;
  passed =
      expect("greetd session prepares VT", vt_console_should_prepare(NULL, NULL, NULL, NULL, "/run/greetd.sock", "1"))
      && passed;
  passed = expect("XDG_VTNR alone prepares VT", vt_console_should_prepare(NULL, NULL, NULL, NULL, NULL, "1")) && passed;
  passed = expect(
               "file log target still prepares VT",
               vt_console_should_prepare(NULL, NULL, NULL, "/tmp/greeter.log", "/run/greetd.sock", "1")
           )
      && passed;
  passed = expect(
               "explicit drm backend prepares VT",
               vt_console_should_prepare(NULL, NULL, "drm,libinput", NULL, "/run/greetd.sock", "1")
           )
      && passed;
  passed =
      expect(
          "nested Wayland skips VT", !vt_console_should_prepare("wayland-0", NULL, NULL, NULL, "/run/greetd.sock", "1")
      )
      && passed;
  passed = expect("nested X11 skips VT", !vt_console_should_prepare(NULL, ":0", NULL, NULL, "/run/greetd.sock", "1"))
      && passed;
  passed =
      expect(
          "headless backend skips VT", !vt_console_should_prepare(NULL, NULL, "headless", NULL, "/run/greetd.sock", "1")
      )
      && passed;
  passed =
      expect(
          "wayland backend skips VT", !vt_console_should_prepare(NULL, NULL, "wayland", NULL, "/run/greetd.sock", "1")
      )
      && passed;
  passed = expect(
               "stderr console debug skips VT",
               !vt_console_should_prepare(NULL, NULL, NULL, "stderr", "/run/greetd.sock", "1")
           )
      && passed;
  passed = expect(
               "STDERR console debug skips VT",
               !vt_console_should_prepare(NULL, NULL, NULL, "STDERR", "/run/greetd.sock", "1")
           )
      && passed;
  passed =
      expect("dash console debug skips VT", !vt_console_should_prepare(NULL, NULL, NULL, "-", "/run/greetd.sock", "1"))
      && passed;
  passed =
      expect(
          "missing GREETD_SOCK and XDG_VTNR skips VT", !vt_console_should_prepare(NULL, NULL, NULL, NULL, NULL, NULL)
      )
      && passed;
  passed =
      expect("empty GREETD_SOCK and XDG_VTNR skips VT", !vt_console_should_prepare("", "", "", "", "", "")) && passed;
  return passed;
}

static bool test_write_sequences(void) {
  bool passed = true;

  int pipe_non_deferred[2];
  if (pipe(pipe_non_deferred) != 0) {
    perror("pipe");
    return false;
  }
  const bool wrote_non_deferred = vt_console_write_clear_sequence(pipe_non_deferred[1], false);
  close(pipe_non_deferred[1]);
  char buf1[64] = {0};
  const ssize_t n1 = read(pipe_non_deferred[0], buf1, sizeof(buf1) - 1);
  close(pipe_non_deferred[0]);
  passed = expect(
               "non-deferred clear hides cursor and erases VT",
               wrote_non_deferred && n1 > 0 && strcmp(buf1, "\033[?25l\033[2J\033[H") == 0
           )
      && passed;

  int pipe_deferred[2];
  if (pipe(pipe_deferred) != 0) {
    perror("pipe");
    return false;
  }
  const bool wrote_deferred = vt_console_write_clear_sequence(pipe_deferred[1], true);
  const bool wrote_post = vt_console_write_post_takeover_clear(pipe_deferred[1]);
  close(pipe_deferred[1]);
  char buf2[128] = {0};
  const ssize_t n2 = read(pipe_deferred[0], buf2, sizeof(buf2) - 1);
  close(pipe_deferred[0]);
  passed = expect(
               "deferred clear emits invisible trigger and post-takeover erase",
               wrote_deferred
                   && wrote_post
                   && n2 > 0
                   && strcmp(buf2, "\033[?25l\033[2J\033[H\033[30;40m.\033[0m\033[2J\033[H") == 0
           )
      && passed;

  return passed;
}

static bool test_deferred_detection(void) {
  char root[] = "/tmp/noctalia-vt-console-XXXXXX";
  if (mkdtemp(root) == NULL) {
    perror("mkdtemp");
    return false;
  }

  char class_dir[PATH_MAX];
  char graphics_dir[PATH_MAX];
  char fb0_dir[PATH_MAX];
  char vtcon_dir[PATH_MAX];
  char vtcon0_dir[PATH_MAX];
  char vtcon0_name[PATH_MAX];
  char vtcon0_bind[PATH_MAX];
  char vtcon1_dir[PATH_MAX];
  char vtcon1_name[PATH_MAX];
  char vtcon1_bind[PATH_MAX];

  snprintf(class_dir, sizeof(class_dir), "%s/class", root);
  snprintf(graphics_dir, sizeof(graphics_dir), "%s/class/graphics", root);
  snprintf(fb0_dir, sizeof(fb0_dir), "%s/class/graphics/fb0", root);
  snprintf(vtcon_dir, sizeof(vtcon_dir), "%s/class/vtconsole", root);
  snprintf(vtcon0_dir, sizeof(vtcon0_dir), "%s/class/vtconsole/vtcon0", root);
  snprintf(vtcon0_name, sizeof(vtcon0_name), "%s/class/vtconsole/vtcon0/name", root);
  snprintf(vtcon0_bind, sizeof(vtcon0_bind), "%s/class/vtconsole/vtcon0/bind", root);
  snprintf(vtcon1_dir, sizeof(vtcon1_dir), "%s/class/vtconsole/vtcon1", root);
  snprintf(vtcon1_name, sizeof(vtcon1_name), "%s/class/vtconsole/vtcon1/name", root);
  snprintf(vtcon1_bind, sizeof(vtcon1_bind), "%s/class/vtconsole/vtcon1/bind", root);

  bool passed = false;
  if (!create_dir(class_dir)
      || !create_dir(graphics_dir)
      || !create_dir(vtcon_dir)
      || !create_dir(vtcon0_dir)
      || !write_text_file(vtcon0_name, "(S) dummy device\n")
      || !write_text_file(vtcon0_bind, "1\n")) {
    fprintf(stderr, "failed to populate mock sysfs\n");
    goto cleanup;
  }

  passed = true;
  passed = expect("no fbdev device means takeover not deferred", !vt_console_fbcon_takeover_deferred(root)) && passed;

  if (!create_dir(fb0_dir)) {
    fprintf(stderr, "failed to create mock fb0\n");
    passed = false;
    goto cleanup;
  }
  passed = expect("fb0 + bound dummy device means deferred", vt_console_fbcon_takeover_deferred(root)) && passed;

  if (!create_dir(vtcon1_dir)
      || !write_text_file(vtcon1_name, "(M) frame buffer device\n")
      || !write_text_file(vtcon1_bind, "0\n")) {
    fprintf(stderr, "failed to create unbound mock fbcon\n");
    passed = false;
    goto cleanup;
  }
  passed = expect("unbound fbcon with bound dummy stays deferred", vt_console_fbcon_takeover_deferred(root)) && passed;

  if (!write_text_file(vtcon0_bind, "0\n") || !write_text_file(vtcon1_bind, "1\n")) {
    fprintf(stderr, "failed to bind mock fbcon\n");
    passed = false;
    goto cleanup;
  }
  passed = expect("bound fbcon clears deferred state", !vt_console_fbcon_takeover_deferred(root)) && passed;

cleanup:
  unlink(vtcon1_bind);
  unlink(vtcon1_name);
  rmdir(vtcon1_dir);
  unlink(vtcon0_bind);
  unlink(vtcon0_name);
  rmdir(vtcon0_dir);
  rmdir(vtcon_dir);
  rmdir(fb0_dir);
  rmdir(graphics_dir);
  rmdir(class_dir);
  rmdir(root);
  return passed;
}

int main(void) {
  bool passed = true;
  passed = test_should_prepare() && passed;
  passed = test_write_sequences() && passed;
  passed = test_deferred_detection() && passed;
  return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
