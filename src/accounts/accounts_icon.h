#pragma once

#include <optional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace accounts {

  struct CachedUser {
    std::string username;
    uid_t uid = 0;
    std::string iconPath;
    std::optional<std::string> realName;
  };

  // Users known to org.freedesktop.Accounts (ListCachedUsers), including
  // previously logged-in FreeIPA/LDAP accounts that NSS enumeration may miss.
  [[nodiscard]] std::vector<CachedUser> listCachedUsers();

  // Returns a readable IconFile path for uid from org.freedesktop.Accounts.
  [[nodiscard]] std::optional<std::string> iconFileForUid(uid_t uid);

  // True when org.freedesktop.Accounts reports PasswordMode SetAtLogin for
  // uid: the password is expired and must be chosen at login (GNOME's
  // "set password at next login", i.e. an empty, expired password).
  [[nodiscard]] bool passwordSetAtLogin(uid_t uid);

} // namespace accounts
