#pragma once

#include <stdbool.h>

// Reports whether the process environment looks like a real VT-backed greeter
// session (as opposed to nested Wayland/X11, headless tests, or explicit
// console-debug logging).
bool vt_console_should_prepare(
    const char* wayland_display, const char* display, const char* wlr_backends, const char* greeter_log,
    const char* greetd_sock, const char* xdg_vtnr
);

// Reports whether deferred framebuffer console (fbcon) takeover is still active
// under sysfs_root (normally "/sys"): at least one fbdev device exists, a dummy
// VT console is bound, and no framebuffer console is bound yet.
bool vt_console_fbcon_takeover_deferred(const char* sysfs_root);

// Writes the ANSI clear sequence to a Linux VT file descriptor. When
// fbcon_deferred is true, also emits an invisible non-erase character so
// dummycon_putcs() notifies fbcon to take over and clear the firmware boot
// framebuffer before DRM takeover.
bool vt_console_write_clear_sequence(int fd, bool fbcon_deferred);

// Erases the VT screen buffer and homes the cursor (used after deferred fbcon
// takeover completes to remove the invisible trigger cell).
bool vt_console_write_post_takeover_clear(int fd);

// Prepares the active Linux VT before wlroots takes DRM master so that when the
// compositor exits on login and the kernel restores fbdev via drm_lastclose(),
// the display shows black instead of a stale firmware/BIOS boot logo or console
// text/cursor.
//
// Returns true when the VT was cleared or clearing does not apply. Returns
// false if the VT is currently in KD_GRAPHICS mode so a caller retrying DRM
// acquisition can try again once the previous DRM master releases the VT.
bool vt_console_prepare_for_drm(void);
