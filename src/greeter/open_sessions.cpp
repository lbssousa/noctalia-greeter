#include "greeter/open_sessions.h"

#include "core/log.h"

#include <cstdlib>
#include <gio/gio.h>
#include <string_view>

namespace {
  constexpr Logger kLog("open-sessions");

  constexpr char kLoginBusName[] = "org.freedesktop.login1";
  constexpr char kLoginObjectPath[] = "/org/freedesktop/login1";
  constexpr char kLoginManagerInterface[] = "org.freedesktop.login1.Manager";
  constexpr char kLoginSessionInterface[] = "org.freedesktop.login1.Session";
  // logind is local and quick; the greeter must not hang on it.
  constexpr int kCallTimeoutMs = 500;

  std::string_view ownSeat() {
    const char* seat = std::getenv("XDG_SEAT");
    return seat != nullptr && seat[0] != '\0' ? std::string_view{seat} : std::string_view{"seat0"};
  }

  // Class "user", not remote, still there (not closing): a session one can go back to.
  bool isOpenUserSession(GDBusConnection* bus, const char* path) {
    GError* error = nullptr;
    GVariant* reply = g_dbus_connection_call_sync(
        bus, kLoginBusName, path, "org.freedesktop.DBus.Properties", "GetAll",
        g_variant_new("(s)", kLoginSessionInterface), G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, kCallTimeoutMs,
        nullptr, &error
    );
    if (reply == nullptr) {
      kLog.debug("could not read session {}: {}", path, error != nullptr ? error->message : "unknown error");
      g_clear_error(&error);
      return false;
    }
    GVariant* props = g_variant_get_child_value(reply, 0);
    const gchar* sessionClass = nullptr;
    const gchar* state = nullptr;
    gboolean remote = TRUE;
    const bool hasClass = g_variant_lookup(props, "Class", "&s", &sessionClass);
    const bool hasState = g_variant_lookup(props, "State", "&s", &state);
    const bool hasRemote = g_variant_lookup(props, "Remote", "b", &remote);
    const bool open = hasClass
        && hasState
        && hasRemote
        && std::string_view{sessionClass} == "user"
        && remote == FALSE
        && (std::string_view{state} == "active" || std::string_view{state} == "online");
    g_variant_unref(props);
    g_variant_unref(reply);
    return open;
  }
} // namespace

namespace greeter {

  std::set<std::string> openSessionUsers() {
    std::set<std::string> users;
    GError* error = nullptr;
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
    if (bus == nullptr) {
      kLog.debug("no system bus: {}", error != nullptr ? error->message : "unknown error");
      g_clear_error(&error);
      return users;
    }
    GVariant* reply = g_dbus_connection_call_sync(
        bus, kLoginBusName, kLoginObjectPath, kLoginManagerInterface, "ListSessions", nullptr,
        G_VARIANT_TYPE("(a(susso))"), G_DBUS_CALL_FLAGS_NONE, kCallTimeoutMs, nullptr, &error
    );
    if (reply == nullptr) {
      kLog.debug("could not list sessions: {}", error != nullptr ? error->message : "unknown error");
      g_clear_error(&error);
      g_object_unref(bus);
      return users;
    }
    const std::string_view seat = ownSeat();
    GVariantIter* iter = nullptr;
    g_variant_get(reply, "(a(susso))", &iter);
    const gchar* id = nullptr;
    guint32 uid = 0;
    const gchar* user = nullptr;
    const gchar* sessionSeat = nullptr;
    const gchar* path = nullptr;
    while (g_variant_iter_next(iter, "(&su&s&s&o)", &id, &uid, &user, &sessionSeat, &path)) {
      if (std::string_view{sessionSeat} != seat || users.contains(user)) {
        continue;
      }
      if (isOpenUserSession(bus, path)) {
        users.emplace(user);
      }
    }
    g_variant_iter_free(iter);
    g_variant_unref(reply);
    g_object_unref(bus);
    return users;
  }

} // namespace greeter
