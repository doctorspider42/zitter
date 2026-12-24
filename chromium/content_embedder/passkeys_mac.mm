// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "passkeys_mac.h"

#import <Foundation/Foundation.h>
#import <Security/Security.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "account_chooser.h"
#include "base/apple/bridging.h"
#include "base/apple/foundation_util.h"
#include "base/apple/scoped_cftyperef.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chromium/prototype/i18n.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "device/fido/authenticator_get_assertion_response.h"
#include "device/fido/fido_authenticator.h"
#include "device/fido/fido_discovery_factory.h"
#include "device/fido/fido_request_handler_base.h"
#include "device/fido/mac/icloud_keychain.h"
#include "device/fido/mac/util.h"
#include "device/fido/public/fido_constants.h"
#include "profile_context.h"
#include "ui/gfx/native_ui_types.h"

namespace zitter::content_embedder {
namespace {

// The access group that tools/macos_signing.py adds when it signs with a
// provisioning profile. Empty in other builds: macOS refuses them the keys.
const std::string& PasskeyAccessGroup() {
  static const base::NoDestructor<std::string> group([] {
    base::apple::ScopedCFTypeRef<SecTaskRef> task(SecTaskCreateFromSelf(nullptr));
    if (!task)
      return std::string();
    base::apple::ScopedCFTypeRef<CFTypeRef> value(SecTaskCopyValueForEntitlement(
        task.get(), CFSTR("keychain-access-groups"), nullptr));
    NSArray* groups = base::apple::CFToNSPtrCast(
        base::apple::CFCast<CFArrayRef>(value.get()));
    for (id entry in groups) {
      NSString* name = base::apple::ObjCCast<NSString>(entry);
      if ([name hasSuffix:@".webauthn"])
        return base::SysNSStringToUTF8(name);
    }
    return std::string();
  }());
  return *group;
}

// The window of `frame`'s page while the person can see it.
gfx::NativeWindow PasskeyWindow(content::RenderFrameHost* frame) {
  if (!frame || !frame->IsActive() ||
      frame->GetBrowserContext()->IsOffTheRecord()) {
    return {};
  }
  auto* page = content::WebContents::FromRenderFrameHost(frame);
  if (!page || page->GetVisibility() != content::Visibility::VISIBLE)
    return {};
  return page->GetTopLevelNativeWindow();
}

class PasskeyRequestDelegate final
    : public content::AuthenticatorRequestClientDelegate {
 public:
  explicit PasskeyRequestDelegate(content::RenderFrameHost& frame)
      : frame_id_(frame.GetGlobalId()) {}

 private:
  using Type = device::AuthenticatorType;
  using Recognized = device::FidoRequestHandlerBase::RecognizedCredential;

  content::RenderFrameHost* frame() const {
    return content::RenderFrameHost::FromID(frame_id_);
  }

  void SetRelyingPartyId(const std::string& rp_id) override { rp_id_ = rp_id; }

  void SetUIPresentation(UIPresentation presentation) override {
    presentation_ = presentation;
  }

  bool IsModal() const {
    return presentation_ == UIPresentation::kModal ||
           presentation_ == UIPresentation::kModalImmediate;
  }

  void ConfigureDiscoveries(
      const url::Origin&, const std::string&, RequestSource source,
      device::FidoRequestType, std::optional<device::ResidentKeyRequirement>,
      device::UserVerificationRequirement, bool, std::optional<std::string_view>,
      bool, device::FidoDiscoveryFactory* discovery_factory) override {
    if (source == RequestSource::kWebAuthentication && IsModal() &&
        !IsVirtualEnvironmentEnabled() &&
        device::fido::icloud_keychain::IsSupported()) {
      if (auto window = PasskeyWindow(frame()))
        discovery_factory->set_nswindow(window);
    }
  }

  // The keys on this Mac wait for OnTransportAvailabilityEnumerated. Without
  // that a sign-in page's autofill request would open Touch ID on load.
  bool EmbedderControlsAuthenticatorDispatch(
      const device::FidoAuthenticator& authenticator) override {
    if (IsVirtualEnvironmentEnabled())
      return false;
    switch (authenticator.GetType()) {
      case Type::kTouchID:
        touch_id_ = authenticator.GetId();
        return true;
      case Type::kICloudKeychain:
        icloud_ = authenticator.GetId();
        return true;
      default:
        return false;
    }
  }

  void OnTransportAvailabilityEnumerated(
      device::FidoRequestHandlerBase::TransportAvailabilityInfo info) override {
    if (IsVirtualEnvironmentEnabled())
      return;
    if (presentation_ == UIPresentation::kPasskeyUpgrade) {
      // Creating a passkey unasked needs a sign-in Zitter doesn't track.
      PostCancel();
      return;
    }
    // Autofill requests stay open until the page replaces or aborts them.
    if (!IsModal())
      return;

    const bool creating =
        info.request_type == device::FidoRequestType::kMakeCredential;
    const bool on_this_mac = info.has_platform_authenticator_credential ==
                             Recognized::kHasRecognizedCredential;
    if (!creating && !on_this_mac && icloud_.empty()) {
      if (presentation_ == UIPresentation::kModalImmediate && not_found_) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, std::move(not_found_));
      } else if (info.has_empty_allow_list) {
        // Any passkey would do and there is none.
        PostCancel();
      }
      // Otherwise the site named its keys: one may be a security key.
      return;
    }
    if (!PasskeyWindow(frame())) {
      if (!touch_id_.empty() || !icloud_.empty())
        PostCancel();
      return;
    }
    // iCloud Keychain shows its own sheet. Touch ID takes the requests it has
    // a key for, and new passkeys when iCloud Keychain is unavailable.
    if (!icloud_.empty() && (creating || !on_this_mac)) {
      Dispatch(icloud_);
      return;
    }
    if (touch_id_.empty())
      return;
    if (info.user_verification_requirement ==
            device::UserVerificationRequirement::kRequired ||
        device::fido::mac::DeviceHasBiometricsAvailable()) {
      Dispatch(touch_id_);
      return;
    }
    // With the lid closed the authenticator asks for nothing unless the site
    // requires it, so a page could use a passkey unnoticed.
    ConfirmTouchId(creating);
  }

  void RegisterActionCallbacks(
      base::OnceClosure cancel_callback, base::OnceClosure not_found,
      base::RepeatingClosure, AccountPreselectedCallback, PasswordSelectedCallback,
      device::FidoRequestHandlerBase::RequestCallback request, base::OnceClosure,
      base::RepeatingClosure,
      base::RepeatingCallback<
          void(device::FidoRequestHandlerBase::BlePermissionCallback)>) override {
    cancel_ = std::move(cancel_callback);
    not_found_ = std::move(not_found);
    request_ = std::move(request);
  }

  void SelectAccount(
      std::vector<device::AuthenticatorGetAssertionResponse> responses,
      base::OnceCallback<void(device::AuthenticatorGetAssertionResponse)>
          callback) override {
    if (IsVirtualEnvironmentEnabled()) {
      AuthenticatorRequestClientDelegate::SelectAccount(std::move(responses),
                                                        std::move(callback));
      return;
    }
    // Touch ID has just confirmed the only account there is.
    if (responses.size() == 1 && dispatched_ == touch_id_ && !touch_id_.empty()) {
      std::move(callback).Run(std::move(responses.front()));
      return;
    }
    AccountChooser::Page page;
    page.title = prototype::T(u"Wybierz konto");
    page.message = prototype::TF(u"Zaloguj się w {} kluczem dostępu.",
                                 {base::UTF8ToUTF16(rp_id_)});
    for (const auto& response : responses) {
      AccountChooser::Account account;
      if (const auto& user = response.user_entity) {
        const auto name = base::UTF8ToUTF16(user->name.value_or(""));
        const auto display = base::UTF8ToUTF16(user->display_name.value_or(""));
        account.name = display.empty() ? name : display;
        if (!display.empty() && name != display)
          account.detail = name;
      }
      page.accounts.push_back(std::move(account));
    }
    page.accept = prototype::T(u"Zaloguj się");
    page.cancel = prototype::T(u"Anuluj");
    responses_ = std::move(responses);
    selected_ = std::move(callback);
    Show(std::move(page),
         base::BindOnce(&PasskeyRequestDelegate::OnAccountChosen,
                        weak_factory_.GetWeakPtr()));
  }

  void OnAccountChosen(AccountChooser::Answer answer,
                       std::optional<size_t> account) {
    if (answer != AccountChooser::Answer::kAccepted || !account ||
        *account >= responses_.size()) {
      PostCancel();
      return;
    }
    // Completing the request deletes this delegate and its dialog.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(selected_),
                                  std::move(responses_[*account])));
  }

  void ConfirmTouchId(bool creating) {
    const std::u16string site = base::UTF8ToUTF16(rp_id_);
    AccountChooser::Page page;
    page.title = creating ? prototype::T(u"Utworzyć klucz dostępu?")
                          : prototype::T(u"Użyć klucza dostępu?");
    page.message =
        creating ? prototype::TF(u"Klucz do {} zostanie zapisany na tym Macu.", {site})
                 : prototype::TF(u"Zaloguj się w {} kluczem dostępu.", {site});
    page.accept = prototype::T(u"Kontynuuj");
    page.cancel = prototype::T(u"Anuluj");
    Show(std::move(page),
         base::BindOnce(&PasskeyRequestDelegate::OnTouchIdConfirmed,
                        weak_factory_.GetWeakPtr()));
  }

  void OnTouchIdConfirmed(AccountChooser::Answer answer, std::optional<size_t>) {
    if (answer != AccountChooser::Answer::kAccepted) {
      PostCancel();
      return;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PasskeyRequestDelegate::CloseAndDispatchTouchId,
                                  weak_factory_.GetWeakPtr()));
  }

  void CloseAndDispatchTouchId() {
    chooser_.reset();
    Dispatch(touch_id_);
  }

  void Show(AccountChooser::Page page, AccountChooser::Done done) {
    auto* page_frame = frame();
    if (PasskeyWindow(page_frame)) {
      chooser_ = AccountChooser::Show(
          *content::WebContents::FromRenderFrameHost(page_frame), std::move(page),
          /*modal=*/true, std::move(done));
      if (chooser_)
        return;
    }
    PostCancel();
  }

  void Dispatch(const std::string& authenticator) {
    dispatched_ = authenticator;
    if (request_)
      request_.Run(authenticator);
  }

  // Cancelling deletes this delegate, so never do it from a callback.
  void PostCancel() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PasskeyRequestDelegate::Cancel,
                                  weak_factory_.GetWeakPtr()));
  }

  void Cancel() {
    if (cancel_)
      std::move(cancel_).Run();
  }

  void StartObserving(device::FidoRequestHandlerBase* request_handler) override {
    observation_.Observe(request_handler);
  }

  void StopObserving(device::FidoRequestHandlerBase*) override {
    observation_.Reset();
  }

  const content::GlobalRenderFrameHostId frame_id_;
  std::string rp_id_;
  UIPresentation presentation_ = UIPresentation::kDisabled;
  // Authenticator IDs; empty while the authenticator is unavailable.
  std::string touch_id_;
  std::string icloud_;
  std::string dispatched_;
  base::OnceClosure cancel_;
  base::OnceClosure not_found_;
  device::FidoRequestHandlerBase::RequestCallback request_;
  std::vector<device::AuthenticatorGetAssertionResponse> responses_;
  base::OnceCallback<void(device::AuthenticatorGetAssertionResponse)> selected_;
  std::unique_ptr<AccountChooser> chooser_;
  base::ScopedObservation<device::FidoRequestHandlerBase,
                          device::FidoRequestHandlerBase::Observer>
      observation_{this};
  base::WeakPtrFactory<PasskeyRequestDelegate> weak_factory_{this};
};

}  // namespace

bool CanUsePasskeys(content::RenderFrameHost* frame) {
  return PasskeyWindow(frame) &&
         (!PasskeyAccessGroup().empty() ||
          device::fido::icloud_keychain::IsSupported());
}

std::optional<device::fido::mac::AuthenticatorConfig> GetTouchIdPasskeyConfig(
    content::BrowserContext& context) {
  if (context.IsOffTheRecord() || PasskeyAccessGroup().empty())
    return std::nullopt;
  auto secret = static_cast<ProfileContext&>(context).GetPasskeySecret();
  if (!secret)
    return std::nullopt;
  return device::fido::mac::AuthenticatorConfig{
      .keychain_access_group = PasskeyAccessGroup(),
      .metadata_secret = std::move(*secret)};
}

std::unique_ptr<content::AuthenticatorRequestClientDelegate>
CreatePasskeyRequestDelegate(content::RenderFrameHost& frame) {
  return std::make_unique<PasskeyRequestDelegate>(frame);
}

}  // namespace zitter::content_embedder
