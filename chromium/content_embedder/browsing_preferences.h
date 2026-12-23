// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// Applies a profile's browsing preferences (Settings: privacy, content and
// readability, languages) to Content's page, renderer and network settings.

#ifndef ZITTER_CONTENT_BROWSING_PREFERENCES_H_
#define ZITTER_CONTENT_BROWSING_PREFERENCES_H_

#include <string>

#include "url/gurl.h"

namespace blink::web_pref {
struct WebPreferences;
}
namespace content {
class BrowserContext;
class NavigationHandle;
class NavigationThrottleRegistry;
class WebContents;
}  // namespace content

namespace zitter::content_embedder {

class ProfilePermissionController;

// The Accept-Language list a profile sends, as comma-separated codes.
std::string BrowsingAcceptLanguages(const ProfilePermissionController& prefs);

void ApplyBrowsingWebPreferences(const ProfilePermissionController& prefs,
                                 blink::web_pref::WebPreferences& web);

// Renderer preferences (referrers, Do Not Track and Global Privacy Control,
// languages, caret browsing) and recomputed web preferences for one page.
void ApplyBrowsingPagePreferences(const ProfilePermissionController& prefs,
                                  content::WebContents& page);

// Third-party cookie blocking and Accept-Language in the profile's network
// context.
void ApplyBrowsingNetworkPreferences(content::BrowserContext& context,
                                     const ProfilePermissionController& prefs);

// Turns on the engine features behind these preferences. Call in the browser
// process before Chromium creates its feature list.
void EnableBrowsingFeatures();

// Applies the preferences to a new page and again whenever they change.
void AttachBrowsingPreferences(content::WebContents& page);

// Whether `url` may load over HTTP: the profile doesn't ask for HTTPS only, the
// host is local, or the person chose HTTP for it on the error page.
bool AllowsHttp(content::BrowserContext& context, const GURL& url);
// The address a top-level load of `url` really connects to: https:// when
// AddHttpsOnlyThrottle() would upgrade it, otherwise `url`.
GURL HttpsUpgradeFor(content::BrowserContext& context, const GURL& url);
// Upgrades top-level http:// navigations to https:// when the profile asks
// for HTTPS only. When HTTPS fails, the error page offers HTTP.
void AddHttpsOnlyThrottle(content::NavigationThrottleRegistry& registry);
// The HTTP address the user asked for when `navigation` is its HTTPS upgrade.
GURL HttpFallbackFor(content::NavigationHandle& navigation);
void AddInitialAdblockThrottle(content::NavigationThrottleRegistry& registry);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_BROWSING_PREFERENCES_H_
