const params = new URLSearchParams(location.search);
const en = params.get("language") === "en";
const t = (pl, english) => en ? english : pl;
const $ = selector => document.querySelector(selector);
document.documentElement.lang = en ? "en" : "pl";
document.documentElement.style.colorScheme = params.get("appearance") === "dark" ? "dark" : "light";
const profile = params.get("profile") || t("Bieżący profil", "Current profile");
$(".zb-profile strong").textContent = profile;
$(".zb-profile strong").title = profile;
$("#clients").textContent = t("Integracje", "Integrations");
$("#scope").textContent = t("Zakres dostępu", "Access");
$(".zb-clients .zb-tail span").textContent = t("Codex i Claude", "Codex and Claude");

const gear = $(".zb-gear");
const back = $(".zb-back button");
gear.ariaLabel = $(".zb-options strong").textContent = t("Ustawienia mostka", "Bridge settings");
$(".zb-options label span").textContent = t("Animuj aktywność", "Animate activity");
$(".zb-options p").textContent = t(
  "Połączenie zostanie wznowione po uruchomieniu Zittera. Integracjami zarządzasz w ustawieniach Asystenta AI.",
  "Zitter reconnects on startup. Manage integrations in AI Assistant settings.");
const motion = $("#motion");
function setMotion(value) {
  motion.checked = value;
  document.body.dataset.motion = String(value);
}
chrome.storage.local.get("motion").then(data => setMotion(data.motion !== false));
motion.onchange = () => {
  setMotion(motion.checked);
  chrome.storage.local.set({ motion: motion.checked });
};
function settings(open) {
  $(".zb-home").hidden = open;
  $(".zb-settings").hidden = !open;
  (open ? back : gear).focus();
}
gear.onclick = () => settings(true);
back.onclick = () => settings(false);
document.onkeydown = event => {
  if (event.key === "Escape" && !$(".zb-settings").hidden) settings(false);
};
const rows = document.querySelectorAll(".zb-list button");
for (const row of rows) {
  row.onclick = () => {
    for (const other of rows) {
      const open = row === other && other.nextElementSibling.hidden;
      other.ariaExpanded = String(open);
      other.nextElementSibling.hidden = !open;
    }
  };
}

const labels = {
  installed: t("Zainstalowano", "Installed"),
  absent: t("Nie dodano", "Not added"),
  missing: t("Brak aplikacji", "App missing"),
  repair: t("Wymaga naprawy", "Repair needed"),
  conflict: t("Inna konfiguracja", "Other configuration"),
  disabled: t("Wyłączono", "Disabled"),
  python: t("Brak Pythona", "Python missing"),
};
async function registrations() {
  const { codex, claude } = await chrome.storage.session.get(["codex", "claude"]);
  document.querySelectorAll(".zb-agent span:last-child").forEach((label, index) => {
    const status = [codex, claude][index];
    label.textContent = status ? labels[status] || t("Nieznany stan", "Unknown") : t("Sprawdzam…", "Checking…");
  });
}
chrome.storage.onChanged.addListener((changes, area) => {
  if (area === "session" && (changes.codex || changes.claude)) registrations();
});
registrations();

const toggle = $(".zb-main");
const states = {
  off: t("Profil rozłączony", "Profile disconnected"),
  pending: t("Łączenie…", "Connecting…"),
  on: t("Profil połączony", "Profile connected"),
  error: t("Brak połączenia · Ponów", "Connection failed · Retry"),
};
let timer;
function render({ phase, activeUntil }) {
  const on = phase === "on";
  document.body.dataset.on = String(on);
  toggle.ariaChecked = String(on);
  toggle.disabled = phase === "pending";
  $(".zb-sub").textContent = states[phase];
  $(".zb-scope .zb-tail span").textContent = on ? t("Karty profilu", "Profile tabs") : t("Brak dostępu", "No access");
  $(".zb-info").textContent = on ? t(
    "Agenci mogą czytać strony i sterować kartami tego profilu. Aby zezwolić na zrzut ekranu, otwórz mostek na wybranej karcie.",
    "Agents can read pages and control tabs in this profile. Open the bridge on a tab to allow screenshots.")
    : t("Połącz profil, by udostępnić jego karty.", "Connect this profile to share its tabs.");
  clearTimeout(timer);
  const remaining = activeUntil - Date.now();
  document.body.dataset.active = String(on && remaining > 0);
  if (on && remaining > 0)
    timer = setTimeout(() => document.body.dataset.active = "false", remaining);
}
const port = chrome.runtime.connect({ name: "bridge-panel" });
port.onMessage.addListener(render);
port.onDisconnect.addListener(() => {
  render({ phase: "error" });
  toggle.disabled = true;
  $(".zb-sub").textContent = t("Otwórz panel ponownie", "Reopen the panel");
});
toggle.onclick = () => {
  toggle.disabled = true;
  port.postMessage("toggle");
};
