// Copyright 2027 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "chromium/content_embedder/lastpass_menu.h"

#include <cassert>

using zitter::content_embedder::LastPassMenu;

int main() {
  const std::string url = "https://example.test/sign-in?continue=%2F";
  const std::string root = "LastPass " + url;
  const std::string title = "Work - Payroll";
  const std::string parent = title + " - 123 " + url;
  const std::string fill = "Fill - 123 " + url;
  LastPassMenu menu;
  const auto choices = [&]() { return menu.ForUrl(url); };
  const auto add_login = [&]() {
    assert(menu.Add(url, root, "", "LastPass", true));
    assert(menu.Add(url, parent, root, title, true));
    assert(menu.Add(url, fill, parent, "Ausfüllen", true));
    assert(choices().size() == 1);
    auto choice = choices().front();
    assert(choice.id == fill && choice.parent == parent &&
           choice.title == title && choice.serial != 0);
    assert(choice.LoginIdentity() == title + " - 123");
    return choice.serial;
  };

  // An action on its own or a card/address with a numeric parent cannot fill.
  menu.Add(url, parent, root, title, true);
  menu.Add(url, fill, parent, "Fill", true);
  assert(choices().empty());
  menu.Add(url, root, "", "LastPass", true);
  menu.Add(url, "123 " + url, root, "Payment card", true);
  menu.Add(url, fill, "123 " + url, "Fill", true);
  assert(choices().empty());

  // The trusted ID, full document URL and parent must all agree.
  menu.Add(url, parent, root, title, true);
  for (const auto* action : {"Copy Password", "Edit", "Add Password",
                             "Save all entered data", "Launch"}) {
    menu.Add(url, std::string(action) + " - 123 " + url, parent, "Fill", true);
  }
  menu.Add(url, fill, parent + "x", "Fill", true);
  menu.Add(url, fill + "x", parent, "Fill", true);
  menu.Add(url, "Fill - 124 " + url, parent, "Fill", true);
  menu.Add(url, fill, parent, "Fill", false);
  for (const auto* invalid : {"", "x", "12 3", "123 - 123", "*", "123\n"}) {
    const auto suffix = std::string(" - ") + invalid + " " + url;
    menu.Add(url, title + suffix, root, title, true);
    menu.Add(url, "Fill" + suffix, title + suffix, "Fill", true);
  }
  assert(choices().empty());

  const auto serial = add_login();
  assert(menu.ForUrl("https://example.test/sign-in").empty());
  assert(menu.ForUrl(url + "#login").empty());
  assert(menu.ForUrl("https://other.example.test/").empty());
  menu.Add(url, fill, parent, "Fill", false);
  assert(choices().empty());
  menu.Add(url, fill, parent, "Fill", true);
  assert(choices().front().serial > serial);

  // Removing an ancestor invalidates even already approved choices.
  for (const auto& id : {fill, parent, root}) {
    const auto before = choices().front().serial;
    menu.Remove(id);
    assert(choices().empty());
    assert(add_login() > before);
  }
  const auto before_clear = choices().front().serial;
  menu.Clear();
  assert(choices().empty());
  assert(add_login() > before_clear);

  // Multiple logins remain distinct even if the labels match.
  const auto second = title + " - 456 " + url;
  menu.Add(url, second, root, title, true);
  menu.Add(url, "Fill - 456 " + url, second, "Fill", true);
  assert(choices().size() == 2);
  assert(choices()[0].serial != choices()[1].serial);
  assert(choices()[0].LoginIdentity() != choices()[1].LoginIdentity());
  menu.Remove(second);
  assert(choices().size() == 1 && choices().front().id == fill);

  // The same record on another path has a different dispatch ID but the
  // same identity. A rename changes that identity, even with the same ID.
  const std::string other = "https://example.test/next?name=a%20b";
  const auto other_root = "LastPass " + other;
  const auto register_other = [&](const std::string& name) {
    const auto item = name + " - 123 " + other;
    menu.Add(other, other_root, "", "LastPass", true);
    menu.Add(other, item, other_root, name, true);
    menu.Add(other, "Fill - 123 " + other, item, "Fill", true);
    auto other_choices = menu.ForUrl(other);
    assert(other_choices.size() == 1);
    return other_choices.front();
  };
  const auto same = register_other(title);
  assert(same.id != fill && same.LoginIdentity() == choices().front().LoginIdentity());
  const auto renamed = register_other("New name");
  assert(renamed.LoginIdentity() != same.LoginIdentity());
  menu.Add(url, root, "", "LastPass", false);
  assert(choices().empty());

  for (const std::string bad_url : {"http://example.test/",
                                    "https://example.test/#other",
                                    "https://example.test/ invalid"}) {
    const auto suffix = " - 123 " + bad_url;
    menu.Add(bad_url, "LastPass " + bad_url, "", "LastPass", true);
    menu.Add(bad_url, title + suffix, "LastPass " + bad_url, title, true);
    menu.Add(bad_url, "Fill" + suffix, title + suffix, "Fill", true);
    assert(menu.ForUrl(bad_url).empty());
  }
}
