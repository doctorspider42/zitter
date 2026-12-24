// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// Passkeys on macOS: Chromium's Touch ID authenticator, with keys kept in the
// keychain access group the app is signed for, and iCloud Keychain when Apple
// has granted the app its browser entitlement.

#ifndef ZITTER_CONTENT_PASSKEYS_MAC_H_
#define ZITTER_CONTENT_PASSKEYS_MAC_H_

#include <memory>
#include <optional>

#include "content/public/browser/authenticator_request_client_delegate.h"
#include "device/fido/mac/authenticator_config.h"

namespace content {
class BrowserContext;
class RenderFrameHost;
}

namespace zitter::content_embedder {

// Whether a page in `frame` can use passkeys stored on this Mac: the frame is
// in the visible page of a regular profile and the app has an authenticator.
bool CanUsePasskeys(content::RenderFrameHost* frame);

// nullopt in private profiles, in builds signed without a passkey access
// group and until the profile's preferences are loaded.
std::optional<device::fido::mac::AuthenticatorConfig> GetTouchIdPasskeyConfig(
    content::BrowserContext& context);

std::unique_ptr<content::AuthenticatorRequestClientDelegate>
CreatePasskeyRequestDelegate(content::RenderFrameHost& frame);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_PASSKEYS_MAC_H_
