// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "browsing_preferences.h"

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/scoped_add_feature_flags.h"
#include "third_party/blink/public/common/features_generated.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/supports_user_data.h"
#include "base/timer/timer.h"
#include "base/task/bind_post_task.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/referrer.h"
#include "third_party/blink/public/mojom/loader/referrer.mojom.h"
#include "error_page.h"
#include "net/base/net_errors.h"
#include "net/base/url_util.h"
#include "net/http/http_util.h"
#include "profile_context.h"
#include "profile_permission_controller.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "third_party/blink/public/common/renderer_preferences/renderer_preferences.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "url/gurl.h"

namespace zitter::content_embedder {
namespace {

using FontMap = blink::web_pref::ScriptFontFamilyMap;

// An empty setting means the engine's own font, not no font.
void SetFont(blink::web_pref::WebPreferences& web,
             FontMap blink::web_pref::WebPreferences::*map,
             const std::string& family) {
  static const base::NoDestructor<blink::web_pref::WebPreferences> defaults;
  if (family.empty())
    web.*map = (*defaults).*map;
  else
    (web.*map)[blink::web_pref::kCommonScript] = base::UTF8ToUTF16(family);
}

std::string DefaultAcceptLanguages() {
  const std::string locale = base::i18n::GetConfiguredLocale();
  if (base::StartsWith(locale, "pl", base::CompareCase::INSENSITIVE_ASCII))
    return "pl,en-US,en";
  return "en-US,en";
}

// Wait only for this profile's first complete engine. Subsequent list updates
// keep using the previous complete engine until its replacement is ready.
class InitialAdblockThrottle final : public content::NavigationThrottle {
 public:
  explicit InitialAdblockThrottle(content::NavigationThrottleRegistry& registry)
      : NavigationThrottle(registry) {}

  const char* GetNameForLogging() override { return "ZitterInitialAdblock"; }

  ThrottleCheckResult WillStartRequest() override {
    auto* profile = static_cast<ProfileContext*>(
        navigation_handle()->GetWebContents()->GetBrowserContext());
    if (!profile->WaitingForInitialAdblock())
      return PROCEED;
    // The engine posts per-page renderer preference updates before notifying
    // us. Queue Resume behind those updates, and cancel it with the navigation.
    subscription_ = profile->OnInitialAdblockReady(base::BindPostTaskToCurrentDefault(
        base::BindOnce(&InitialAdblockThrottle::ContinueNavigation, weak_.GetWeakPtr())));
    return DEFER;
  }

 private:
  void ContinueNavigation() { Resume(); }
  base::CallbackListSubscription subscription_;
  base::WeakPtrFactory<InitialAdblockThrottle> weak_{this};
};

// Sites the user opened over HTTP after HTTPS failed. Kept until the profile
// closes, so each site asks at most once per start.
class HttpAllowedHosts final : public base::SupportsUserData::Data {
 public:
  static std::set<std::string>& For(content::BrowserContext& context) {
    constexpr char kKey[] = "zitter.content.http_allowed_hosts";
    auto* hosts = static_cast<HttpAllowedHosts*>(context.GetUserData(kKey));
    if (!hosts) {
      auto created = std::make_unique<HttpAllowedHosts>();
      hosts = created.get();
      context.SetUserData(kKey, std::move(created));
    }
    return hosts->hosts_;
  }

 private:
  std::set<std::string> hosts_;
};

// The tab's last navigation that was moved from HTTP to HTTPS.
class HttpsUpgrade final : public content::WebContentsUserData<HttpsUpgrade> {
 public:
  ~HttpsUpgrade() override = default;

  void Start(const GURL& http, content::NavigationController::LoadURLParams params) {
    http_ = http;
    https_ = params.url;
    timed_out_ = false;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&HttpsUpgrade::Load, weak_.GetWeakPtr(), std::move(params)));
    // A server that drops HTTPS packets would otherwise hold the tab for the
    // system's whole connection timeout.
    timer_.Start(FROM_HERE, base::Seconds(10),
                 base::BindOnce(&HttpsUpgrade::OnTimeout, base::Unretained(this)));
  }

  const GURL& http() const { return http_; }
  const GURL& https() const { return https_; }
  bool TakeTimeout(const GURL& url) {
    return url == https_ && std::exchange(timed_out_, false);
  }

 private:
  friend WebContentsUserData;
  explicit HttpsUpgrade(content::WebContents* page) : WebContentsUserData(*page) {}

  void Load(content::NavigationController::LoadURLParams params) {
    GetWebContents().GetController().LoadURLWithParams(params);
  }

  void OnTimeout() {
    auto& controller = GetWebContents().GetController();
    const auto* pending = controller.GetPendingEntry();
    if (!pending || pending->GetURL() != https_)
      return;
    // HttpsOnlyThrottle fails this load at once, which shows the error page.
    timed_out_ = true;
    controller.LoadURLWithParams(content::NavigationController::LoadURLParams(https_));
  }

  GURL http_;
  GURL https_;
  bool timed_out_ = false;
  base::OneShotTimer timer_;
  base::WeakPtrFactory<HttpsUpgrade> weak_{this};
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(HttpsUpgrade);

GURL UpgradedUrl(const GURL& url) {
  GURL::Replacements secure;
  secure.SetSchemeStr(url::kHttpsScheme);
  if (url.port() == "80")
    secure.ClearPort();
  return url.ReplaceComponents(secure);
}

class HttpsOnlyThrottle final : public content::NavigationThrottle {
 public:
  explicit HttpsOnlyThrottle(content::NavigationThrottleRegistry& registry)
      : NavigationThrottle(registry) {}

  ThrottleCheckResult WillStartRequest() override {
    auto& navigation = *navigation_handle();
    auto* upgrade = HttpsUpgrade::FromWebContents(navigation.GetWebContents());
    if (upgrade && upgrade->TakeTimeout(navigation.GetURL()))
      return {CANCEL, net::ERR_TIMED_OUT};
    if (upgrade && navigation.GetURL() == upgrade->http() &&
        navigation.GetWebContents()->GetLastCommittedURL() == upgrade->https() &&
        IsErrorPageClick(navigation)) {
      AllowedHosts().insert(navigation.GetURL().GetHost());
    }
    return Check();
  }
  ThrottleCheckResult WillRedirectRequest() override { return Check(); }
  const char* GetNameForLogging() override { return "ZitterHttpsOnly"; }

 private:
  std::set<std::string>& AllowedHosts() {
    return HttpAllowedHosts::For(*navigation_handle()->GetWebContents()->GetBrowserContext());
  }

  ThrottleCheckResult Check() {
    auto& navigation = *navigation_handle();
    const GURL& url = navigation.GetURL();
    // Loading the address again would lose a submitted form.
    if (!navigation.IsInPrimaryMainFrame() || !url.SchemeIs(url::kHttpScheme) ||
        navigation.GetRequestMethod() != "GET") {
      return PROCEED;
    }
    auto* contents = navigation.GetWebContents();
    if (AllowsHttp(*contents->GetBrowserContext(), url))
      return PROCEED;
    const GURL upgraded = UpgradedUrl(url);
    // A site that redirects its HTTPS address back to HTTP keeps HTTP.
    for (const auto& previous : navigation.GetRedirectChain()) {
      if (previous == upgraded)
        return PROCEED;
    }
    content::NavigationController::LoadURLParams params(upgraded);
    params.transition_type = navigation.GetPageTransition();
    params.referrer = content::Referrer(navigation.GetReferrer().url,
                                        navigation.GetReferrer().policy);
    HttpsUpgrade::CreateForWebContents(contents);
    HttpsUpgrade::FromWebContents(contents)->Start(url, std::move(params));
    return CANCEL_AND_IGNORE;
  }
};

class BrowsingPage final : public content::WebContentsUserData<BrowsingPage> {
 public:
  ~BrowsingPage() override = default;

 private:
  friend WebContentsUserData;

  explicit BrowsingPage(content::WebContents* page)
      : WebContentsUserData(*page),
        subscription_(Preferences().ObserveBrowsingPreferences(base::BindRepeating(
            &BrowsingPage::Apply, base::Unretained(this), /*initial=*/false))) {
    Apply(/*initial=*/true);
  }

  ProfilePermissionController& Preferences() {
    return static_cast<ProfileContext*>(GetWebContents().GetBrowserContext())
        ->site_permissions();
  }

  void Apply(bool initial) {
    auto& prefs = Preferences();
    ApplyBrowsingPagePreferences(prefs, GetWebContents());
    ApplyBrowsingNetworkPreferences(*GetWebContents().GetBrowserContext(), prefs);
    const bool muted = !prefs.BrowsingFlag("sound");
    // A new page starts muted only when sound is off; a change applies to all.
    if (!initial || muted)
      GetWebContents().SetAudioMuted(muted);
  }

  base::CallbackListSubscription subscription_;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(BrowsingPage);

}  // namespace

void EnableBrowsingFeatures() {
  base::ScopedAddFeatureFlags features(base::CommandLine::ForCurrentProcess());
  features.EnableIfNotSet(blink::features::kGlobalPrivacyControlApi);
}

void AttachBrowsingPreferences(content::WebContents& page) {
  BrowsingPage::CreateForWebContents(&page);
}

bool AllowsHttp(content::BrowserContext& context, const GURL& url) {
  // Local names and addresses can't get public certificates.
  return !static_cast<ProfileContext&>(context).site_permissions().BrowsingFlag("https_only") ||
         net::IsLocalhost(url) || net::IsHostnameNonUnique(url.HostNoBrackets()) ||
         HttpAllowedHosts::For(context).contains(url.GetHost());
}

GURL HttpsUpgradeFor(content::BrowserContext& context, const GURL& url) {
  return url.SchemeIs(url::kHttpScheme) && !AllowsHttp(context, url) ? UpgradedUrl(url) : url;
}

std::string BrowsingAcceptLanguages(const ProfilePermissionController& prefs) {
  std::string languages;
  base::RemoveChars(prefs.BrowsingText("accept_languages"), " ", &languages);
  return languages.empty() ? DefaultAcceptLanguages() : languages;
}

void ApplyBrowsingWebPreferences(const ProfilePermissionController& prefs,
                                 blink::web_pref::WebPreferences& web) {
  web.images_enabled = prefs.BrowsingFlag("images");
  web.javascript_enabled = prefs.BrowsingFlag("javascript");
  web.hyperlink_auditing_enabled = prefs.BrowsingFlag("link_auditing");
  web.default_font_size = prefs.BrowsingNumber("font_size");
  web.default_fixed_font_size = prefs.BrowsingNumber("fixed_font_size");
  web.minimum_font_size = prefs.BrowsingNumber("minimum_font_size");
  SetFont(web, &blink::web_pref::WebPreferences::standard_font_family_map, prefs.BrowsingText("font_standard"));
  SetFont(web, &blink::web_pref::WebPreferences::serif_font_family_map, prefs.BrowsingText("font_serif"));
  SetFont(web, &blink::web_pref::WebPreferences::sans_serif_font_family_map, prefs.BrowsingText("font_sans"));
  SetFont(web, &blink::web_pref::WebPreferences::fixed_font_family_map, prefs.BrowsingText("font_fixed"));
}

void ApplyBrowsingPagePreferences(const ProfilePermissionController& prefs,
                                  content::WebContents& page) {
  auto& renderer = *page.GetMutableRendererPrefs();
  renderer.enable_referrers = prefs.BrowsingFlag("referrers");
  // One request, sent both ways: Do Not Track and Global Privacy Control.
  renderer.enable_do_not_track = prefs.BrowsingFlag("do_not_track");
  renderer.is_global_privacy_control_setting_enabled = renderer.enable_do_not_track;
  renderer.caret_browsing_enabled = prefs.BrowsingFlag("caret_browsing");
  renderer.accept_languages = BrowsingAcceptLanguages(prefs);
  page.SyncRendererPrefs();
  page.NotifyPreferencesChanged();
}

void ApplyBrowsingNetworkPreferences(content::BrowserContext& context,
                                     const ProfilePermissionController& prefs) {
  auto* partition = context.GetDefaultStoragePartition();
  partition->GetCookieManagerForBrowserProcess()->BlockThirdPartyCookies(
      prefs.BrowsingFlag("third_party_cookies"));
  partition->GetNetworkContext()->SetAcceptLanguage(
      net::HttpUtil::GenerateAcceptLanguageHeader(BrowsingAcceptLanguages(prefs)));
}

void AddInitialAdblockThrottle(content::NavigationThrottleRegistry& registry) {
  auto& navigation = registry.GetNavigationHandle();
  auto* profile = static_cast<ProfileContext*>(
      navigation.GetWebContents()->GetBrowserContext());
  if (navigation.GetURL().SchemeIsHTTPOrHTTPS() && profile->WaitingForInitialAdblock())
    registry.AddThrottle(std::make_unique<InitialAdblockThrottle>(registry));
}

GURL HttpFallbackFor(content::NavigationHandle& navigation) {
  const auto* upgrade = HttpsUpgrade::FromWebContents(navigation.GetWebContents());
  return upgrade && navigation.GetURL() == upgrade->https() ? upgrade->http() : GURL();
}

void AddHttpsOnlyThrottle(content::NavigationThrottleRegistry& registry) {
  if (registry.GetNavigationHandle().IsInPrimaryMainFrame())
    registry.AddThrottle(std::make_unique<HttpsOnlyThrottle>(registry));
}

}  // namespace zitter::content_embedder
