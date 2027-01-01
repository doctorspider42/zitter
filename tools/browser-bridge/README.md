# Zitter Browser Bridge

Connect Claude Code and Codex to the tabs of one running Zitter profile.
In **Settings → AI Assistant**, choose **Add to Codex** or **Add to Claude Code**.
Setup uses the installed client CLI and Python 3.10+ with venv. The first
installation downloads the MCP package and its dependencies. Both clients
share a per-user environment. Repeating setup checks the existing entry and
repairs an environment whose packages no longer load.

On macOS, files written by Zitter's child processes are quarantined, and
Gatekeeper blocks the packages' native libraries because they are not notarized.
Setup removes the quarantine attribute from the libraries in this environment only.

Click **Zitter Browser Bridge** in the extensions menu of the desired profile.
Use the profile switch to connect or disconnect. Pulses indicate recent commands. **Settings → AI Assistant → Browser control from Claude and Codex**
disables the built-in extension for all profiles and disconnects active clients. Closing Zitter also ends
the connection. The bridge remembers your chosen profile. The next
`launch_browser`, `list_tabs` or `open_tab` can start its Zitter workspace
and reconnect. Switching off the profile clears the profile's
opt-in. Open a new agent chat after registering or updating the MCP server.

Try asking the agent to list the Zitter tabs, summarize a particular tab,
or fill a form and read back the result. The bridge supports HTTP(S) page
text, element IDs, clicks, text fields, select menus, scrolling, visible-tab
JPEG screenshots, and tab creation, selection, navigation, reload and close.
To capture another tab, open the extension popup in that tab.
Read the page again after navigation or when a reference expires. Clicking
uses DOM activation. Sites requiring trusted physical input, browser dialogs
and native Zitter settings are outside this extension's API.

Enabling the bridge gives connected local clients access to this profile's
tabs, including signed-in pages. Both clients share a connection and the
latest element references. Client tool approvals are configured in each
client. The built-in assistant's conversation permissions apply only to that
assistant. The bridge reuses its page reader and protected-field checks.

## Optional LastPass fill

Turn on **Settings → AI Assistant → Autofill with LastPass** and unlock the
official LastPass extension in the connected profile. If Zitter shows
**Repair · Codex** or **Repair · Claude Code**, click it to update the
adapter and start a new chat. The built-in assistant can stay off.

`lastpass_fill(tab)` accepts only the integer ID of the active HTTPS tab.
Choose a login in Zitter and click **Fill**. Leave **Allow for this site**
unchecked for a one-time fill. Check it to let future foreground automations
reuse that login without a new Zitter prompt. This approval covers Browser
Bridge and the built-in assistant in this profile on this exact HTTPS origin.
Subdomains, different ports and other profiles need separate approval.

Use **Revoke permission** for a site under **Autofill with LastPass** in AI
Assistant settings. Switching autofill off clears all site approvals.
Clients cannot choose a login or manage these permissions.

A response of `{"requested": true}` acknowledges the request in both cases.
It gives the client no account details or fill result. Finish signing in
yourself. The filled document stays off limits to the bridge and built-in
assistant, including screenshots, until a new document loads.
See [LastPass fill](../../docs/ai-assistant.md#lastpass-fill) for the scope
and extension compatibility.

## Manual Windows setup

From the checkout in PowerShell, with Python 3.10 or later:

```powershell
$bridgeDir = Join-Path $env:LOCALAPPDATA ZitterBrowserBridge
python -m venv "$bridgeDir/venv"
$bridgePython = "$bridgeDir/venv/Scripts/python.exe"
& $bridgePython -m pip install -e tools/browser-bridge
& $bridgePython tools/browser-bridge/install.py
$bridgeServer = "$bridgeDir/venv/Scripts/zitter-browser-mcp.exe"
codex mcp add zitter-browser -- $bridgeServer
claude mcp add --scope user zitter-browser -- $bridgeServer
```

The installer registers the native host under the current Windows user. Keep the
checkout and virtual environment at their installed paths. To run the
end-to-end check on a hidden desktop:

```powershell
& $bridgePython tools/browser-bridge/verify_windows.py
```

The test uses the local Content build, a disposable workspace and a local
fixture page. It exercises the extension through an MCP stdio client and
checks that disconnecting closes access.

## Manual macOS setup

Create a virtual environment and install this directory with pip as above.
Run its Python with `install.py --hosts-dir "/path/to/workspace/NativeMessagingHosts"`,
where the supplied directory sits beside the Zitter profile directories.
Register the environment's `bin/zitter-browser-mcp` executable with each
client. The macOS transport uses an authenticated Unix socket.
