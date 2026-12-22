#ifndef ZITTER_CHROMIUM_PROTOTYPE_WORKSPACE_FRAME_MAC_H_
#define ZITTER_CHROMIUM_PROTOTYPE_WORKSPACE_FRAME_MAC_H_

#include <optional>

namespace gfx {
class Insets;
class Rect;
}

namespace views {
class NativeWidget;
class Widget;
}

namespace zitter::prototype {
// A titled, resizable NSWindow whose content extends under a transparent
// titlebar. Owned by its NSWindow, like any NativeWidgetMac.
void SetWorkspaceNativeAppearance(views::Widget* widget, std::optional<bool> dark);
// Install the native material behind the panel's composited contents.
bool SetWorkspacePanelMaterial(views::Widget* widget, bool enabled);
bool SetWorkspaceMenuMaterial(views::Widget* widget, const gfx::Insets& insets,
                              int corner_radius);
bool WorkspaceAllowsTransparency();
bool SetWorkspaceSidebarMaterial(views::Widget* widget);
void SetWorkspaceSidebarMaterialOffset(views::Widget* widget, double offset);
bool SetWorkspaceAssistantMaterial(views::Widget* widget, bool enabled,
                                   const gfx::Insets& insets, int corner_radius);
views::NativeWidget* CreateWorkspaceNativeWidget(views::Widget* widget);
// Whether macOS is still animating |widget| into or out of full screen. The
// window can't take child windows until the animation ends.
bool IsWorkspaceFullscreenTransition(views::Widget* widget);
bool IsWorkspaceOnActiveSpace(views::Widget* widget);
// Whether macOS shows |child| on the active desktop as a part of |widget|.
bool IsWorkspaceChildAttached(views::Widget* widget, views::Widget* child);
// Centers the native traffic lights |center_y| points below the window top
// and keeps them there across AppKit titlebar relayouts. Returns their union
// in window coordinates (top-left origin), or an empty rect when the window
// shows none (full screen, panels).
gfx::Rect AlignWorkspaceWindowButtons(views::Widget* widget, int center_y);
// Whether macOS opens https links in this app.
bool IsZitterDefaultBrowser();
// Asks macOS to open web links here; macOS confirms with the user.
void RequestDefaultBrowser();
}  // namespace zitter::prototype

#endif
