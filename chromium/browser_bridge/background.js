// The packager bundles the assistant's isolated-world page reader as pageAction.
importScripts("page.js");
self.addEventListener("install", event => event.waitUntil(self.skipWaiting()));

const pageTools = new Set(["read_page", "click", "type", "select", "scroll"]);
function accessibleUrl(url) {
  // Zitter omits the URL while the document is protected. Never put a
  // rejected URL or its parse error into an agent response.
  if (!url) return null;
  let parsed;
  try { parsed = new URL(url); } catch { return null; }
  if (!["http:", "https:"].includes(parsed.protocol) ||
      /(^|\.)lastpass\.(com|eu)\.*$/i.test(parsed.hostname)) return null;
  return parsed.href;
}

function webUrl(url) {
  const allowed = accessibleUrl(url);
  if (!allowed) throw new Error("Choose an unprotected HTTP or HTTPS page.");
  return allowed;
}

function summary({ id, title, url, active }) {
  return accessibleUrl(url) ? { id, title, url, active } : { id, active };
}

async function perform(request) {
  const { tool, tab, url, element, text, value, dy, dx } = request;
  switch (tool) {
    case "list_tabs": return (await chrome.tabs.query({})).map(summary);
    case "open_tab": return summary(await chrome.tabs.create({ url: webUrl(url) }));
    case "navigate": return summary(await chrome.tabs.update(tab, { url: webUrl(url) }));
    case "activate_tab": return summary(await chrome.tabs.update(tab, { active: true }));
    case "close_tab": await chrome.tabs.remove(tab); return { ok: true };
    case "back": await chrome.tabs.goBack(tab); return { ok: true };
    case "forward": await chrome.tabs.goForward(tab); return { ok: true };
    case "reload": await chrome.tabs.reload(tab); return { ok: true };
    case "lastpass_fill": {
      if (Object.keys(request).length !== 2 || !Number.isInteger(tab) || tab < 1 || tab > 2147483647)
        throw new Error("LastPass requires only a tab ID.");
      await chrome.tabs.zitterLastPassFill(tab);
      return { requested: true };
    }
    case "screenshot": {
      const [current] = await chrome.tabs.query({ active: true, currentWindow: true });
      webUrl(current?.url);
      let image;
      try {
        image = await chrome.tabs.captureVisibleTab(undefined, { format: "jpeg", quality: 72 });
      } catch (error) {
        if (error.message.includes("activeTab"))
          throw new Error("To allow a screenshot, open Zitter Browser Bridge from the extension icon on this tab.");
        throw new Error("Cannot capture this page.");
      }
      webUrl((await chrome.tabs.get(current.id)).url);
      return image.slice(image.indexOf(",") + 1);
    }
    default: {
      if (!pageTools.has(tool)) throw new Error("Unknown browser operation.");
      const before = await chrome.tabs.get(tab);
      webUrl(before.url);
      const documentId = before.zitterDocumentId;
      if (typeof documentId !== "string" || !documentId)
        throw new Error("Cannot access this document.");
      const args = { tool, confirmed: true, native_only: true, edit_in_renderer: true };
      Object.assign(args, JSON.parse(JSON.stringify({ element, text, value, dy, dx })));
      let frame;
      try {
        [frame] = await chrome.scripting.executeScript({
          target: { tabId: tab, documentIds: [documentId] }, func: pageAction, args: [args]
        });
      } catch {
        throw new Error("Cannot access this page.");
      }
      // Another client or the built-in assistant can request protection
      // while the isolated-world reader is running.
      const after = await chrome.tabs.get(tab);
      webUrl(after.url);
      if (after.zitterDocumentId !== documentId || frame?.documentId !== documentId)
        throw new Error("The document changed. Read the page again.");
      if (frame?.result?.url) webUrl(frame.result.url);
      if (!frame?.result || frame.result.error)
        throw new Error(frame?.result?.error || "No response from this page.");
      return frame.result;
    }
  }
}

let connection;
let phase = "off";
let activeUntil = 0;
const panels = new Set();
function publish() {
  for (const panel of panels) panel.postMessage({ phase, activeUntil });
}
function status(badge, title) {
  phase = ({ ON: "on", "!": "error", "...": "pending" })[badge] || "off";
  activeUntil = 0;
  publish();
  chrome.action.setBadgeText({ text: badge });
  chrome.action.setTitle({ title });
}
let generation = 0;
function connect(profile, resume) {
  status("...", "Connecting Zitter Browser Bridge");
  const port = chrome.runtime.connectNative("zitter.browser_bridge");
  connection = port;
  port.onDisconnect.addListener(() => {
    const message = chrome.runtime.lastError?.message;
    if (connection !== port) return;
    connection = undefined;
    status("!", message || "Disconnected. Click to reconnect.");
  });
  port.onMessage.addListener(async request => {
    if (connection !== port) return;
    if (request.hello) {
      port.postMessage({ profile, resume });
      return;
    }
    if (request.ready) {
      await chrome.storage.local.set({ bridgeProfile: profile });
      if (connection === port) status("ON", "Zitter Browser Bridge");
      return;
    }
    activeUntil = Date.now() + 2300;
    publish();
    let response;
    try { response = { result: await perform(request) }; }
    catch (error) { response = { error: error.message }; }
    if (connection === port) port.postMessage(response);
  });
}

async function toggleBridge() {
  const ticket = ++generation;
  if (connection) {
    const port = connection;
    connection = undefined;
    port.disconnect();
    await chrome.storage.local.remove("bridgeProfile");
    status("", "Connect Zitter Browser Bridge");
    return;
  }
  const { bridgeProfile } = await chrome.storage.local.get("bridgeProfile");
  if (generation === ticket) connect(bridgeProfile || crypto.randomUUID(), false);
}

chrome.runtime.onConnect.addListener(panel => {
  if (panel.name !== "bridge-panel" || panel.sender?.id !== chrome.runtime.id ||
      panel.sender.url?.split("?")[0] !== chrome.runtime.getURL("popup.html")) return;
  panels.add(panel);
  panel.onDisconnect.addListener(() => panels.delete(panel));
  panel.onMessage.addListener(message => {
    if (message === "toggle" && phase !== "pending") {
      toggleBridge().catch(() => status("!", "Cannot connect Zitter Browser Bridge"));
    }
  });
  panel.postMessage({ phase, activeUntil });
});

chrome.storage.local.get("bridgeProfile").then(({ bridgeProfile }) => {
  if (bridgeProfile && !generation && !connection) connect(bridgeProfile, true);
});
