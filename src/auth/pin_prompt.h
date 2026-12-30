#pragma once
#include <string_view>

namespace pam_helper {
  [[nodiscard]] inline bool isPinPrompt(std::string_view text) {
    const auto letter = [](char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'); };
    for (std::size_t at = text.find("PIN"); at != std::string_view::npos; at = text.find("PIN", at + 1)) {
      if ((at == 0 || !letter(text[at - 1])) && (at + 3 >= text.size() || !letter(text[at + 3]))) {
        return true;
      }
    }
    return false;
  }

} // namespace pam_helper
