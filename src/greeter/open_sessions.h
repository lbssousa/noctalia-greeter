#pragma once

#include <set>
#include <string>

namespace greeter {

  // Users with a local session open on this greeter's seat, as logind lists them: the user list marks
  // them with a padlock, and their fingerprint can unlock that session instead of starting a new one.
  // Synchronous, with a short timeout per call; empty without logind.
  [[nodiscard]] std::set<std::string> openSessionUsers();

} // namespace greeter
