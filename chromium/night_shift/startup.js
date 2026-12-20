// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

// Registered only for enabled top-level sites. Cover the first paint while
// the worker loads the compatibility index, even on a cold start.
(() => {
    if (!document.documentElement) return;
    const style = document.createElement("style");
    // Only the page itself turns dark. An opaque fill on every element would
    // also fill the transparent layers that pages keep above their content
    // (popup hosts, fixed overlays) and hide the whole page until the theme
    // arrives, so the elements only drop their own light backgrounds.
    style.textContent = `
        html, body {
            background-color: #181a1b !important;
            color: #e8e6e3 !important;
        }
        body * {
            background-color: transparent !important;
            color: #e8e6e3 !important;
        }`;
    document.documentElement.append(style);
    const clear = () => {
        clearTimeout(timer);
        style.remove();
        delete globalThis.zitterNightShiftClearStartup;
    };
    const timer = setTimeout(clear, 2000);
    globalThis.zitterNightShiftClearStartup = clear;
})();
