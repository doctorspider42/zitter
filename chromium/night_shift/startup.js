// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

// Registered only for enabled top-level sites. Cover the first paint while
// the worker loads the compatibility index, even on a cold start.
(() => {
    if (!document.documentElement) return;
    const style = document.createElement("style");
    style.textContent = `
        html, body, body * {
            background-color: #181a1b !important;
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
