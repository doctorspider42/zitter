// Copyright 2027 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "lastpass_menu.h"

namespace zitter::content_embedder {

LastPassMenu::LastPassMenu() = default;
LastPassMenu::~LastPassMenu() = default;

bool LastPassMenu::Add(std::string_view url, std::string_view id,
                       std::string_view parent, std::string_view title, bool enabled) {
  if (!url.starts_with("https://") || url.size() > 8192 ||
      url.find_first_of("# \n\r\t") != std::string_view::npos ||
      !id.ends_with(url))
    return true;
  id.remove_suffix(url.size());
  if (!id.ends_with(' '))
    return true;
  id.remove_suffix(1);
  auto page = pages_.find(url);
  if (id == "LastPass" && parent.empty()) {
    if (page != pages_.end())
      pages_.erase(page);
    if (!enabled || title != "LastPass")
      return true;
    if (pages_.size() >= 256)
      return false;
    pages_.try_emplace(std::string(url));
    return true;
  }
  if (page == pages_.end())
    return true;

  // LastPass 4.159 uses "Fill - <id>" for every type of item, including
  // payment cards. Only passwords register a "<title> - <id>" parent
  // under the root. Other item types use just the record ID as parent.
  const auto split = id.rfind(" - ");
  if (split == std::string_view::npos)
    return true;
  const auto label = id.substr(0, split);
  const auto number = id.substr(split + 3);
  if (number.empty() || number.size() > 32 ||
      number.find_first_not_of("0123456789") != std::string_view::npos)
    return true;
  const std::string suffix = " " + std::string(url);
  auto& records = page->second;
  if (parent == "LastPass" + suffix && label == title && label != "Fill") {
    records.erase(std::string(number));
    if (!enabled || title.empty() || title.size() > 512 ||
        title.find_first_of("\r\n\0", 0, 3) != std::string_view::npos)
      return true;
    if (records.size() >= 20)
      return false;
    records.emplace(std::string(number), Record{std::string(title)});
  } else if (label == "Fill") {
    auto item = records.find(number);
    if (item != records.end() &&
        parent == item->second.title + " - " + std::string(number) + suffix)
      item->second.serial = enabled ? ++serial_ : 0;
  }
  return true;
}

void LastPassMenu::Remove(std::string_view id) {
  const auto split = id.rfind(' ');
  if (split == std::string_view::npos)
    return;
  auto page = pages_.find(id.substr(split + 1));
  if (page == pages_.end())
    return;
  id = id.substr(0, split);
  if (id == "LastPass") {
    pages_.erase(page);
    return;
  }
  const auto separator = id.rfind(" - ");
  if (separator == std::string_view::npos)
    return;
  auto item = page->second.find(id.substr(separator + 3));
  if (item == page->second.end())
    return;
  const auto label = id.substr(0, separator);
  if (label == item->second.title)
    page->second.erase(item);
  else if (label == "Fill")
    item->second.serial = 0;
}

void LastPassMenu::Clear() { pages_.clear(); }

std::vector<LastPassMenu::Choice> LastPassMenu::ForUrl(std::string_view url) const {
  std::vector<Choice> result;
  const auto page = pages_.find(url);
  if (page == pages_.end())
    return result;
  for (const auto& [number, item] : page->second) {
    if (!item.serial)
      continue;
    const auto suffix = " - " + number + " " + std::string(url);
    result.push_back({"Fill" + suffix, item.title + suffix, item.title,
                      item.serial});
  }
  return result;
}

}  // namespace zitter::content_embedder
