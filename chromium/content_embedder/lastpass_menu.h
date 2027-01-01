// Copyright 2027 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CONTENT_LASTPASS_MENU_H_
#define ZITTER_CONTENT_LASTPASS_MENU_H_

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace zitter::content_embedder {

// Private to one profile and the verified LastPass extension. Compare
// documentUrlPatterns verbatim with the actual HTTPS URL sans fragment.
// Only the native chooser and event dispatcher may see these menu entries.
class LastPassMenu {
 public:
  struct Choice {
    std::string id;
    std::string parent;
    std::string title;
    uint64_t serial;

    // The verified parent is "<title> - <vault record ID> <URL>". Only the
    // title can contain spaces. Keep the original title so a rename revokes
    // a remembered choice even if the display labels would look identical.
    std::string_view LoginIdentity() const {
      return std::string_view(parent).substr(0, parent.rfind(' '));
    }
  };

  LastPassMenu();
  ~LastPassMenu();

  bool Add(std::string_view url, std::string_view id, std::string_view parent,
           std::string_view title, bool enabled);
  void Remove(std::string_view id);
  void Clear();
  std::vector<Choice> ForUrl(std::string_view url) const;

 private:
  struct Record {
    std::string title;
    uint64_t serial = 0;
  };
  using Records = std::map<std::string, Record, std::less<>>;
  std::map<std::string, Records, std::less<>> pages_;
  // Keep old approvals invalid through re-registration and removeAll().
  uint64_t serial_ = 0;
};

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_LASTPASS_MENU_H_
