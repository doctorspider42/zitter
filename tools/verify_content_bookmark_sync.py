#!/usr/bin/env python3
"""Exercise bookmark reconciliation in two disposable desktop workspaces."""

import argparse
import base64
import hashlib
import json
import os
import plistlib
import secrets
import sqlite3
import subprocess
import tempfile
import threading
import time
import uuid
from contextlib import closing, contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from verify_content_automation import ROOT, expect, request, temporary_workspace, wait
from windows_test_desktop import parse_probe_args


def read_json(path):
    return json.loads(path.read_bytes())


def write_json(path, value):
    path.write_text(json.dumps(value), encoding="utf-8")


def shard_directory(folder):
    return folder / "Zitter Bookmarks" / "sync-v2"


def device_index(root, folder):
    device = read_json(root / "BookmarkSync.json")["device"]
    return shard_directory(folder) / f"index-{device}.json"


def read_partition(index_path, key):
    digest = read_json(index_path)["shards"][key]
    path = index_path.parent / (digest + ".json")
    contents = path.read_bytes()
    assert hashlib.sha256(contents).hexdigest() == digest
    return json.loads(contents)


def write_partition_fixture(folder, device, key, partition):
    directory = shard_directory(folder)
    directory.mkdir(parents=True, exist_ok=True)
    contents = json.dumps(partition, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    digest = hashlib.sha256(contents).hexdigest()
    (directory / (digest + ".json")).write_bytes(contents)
    write_json(directory / f"index-{device}.json", {"format": 2, "shards": {key: digest}})


def pin(name, **overrides):
    return dict({"id": name, "parent_id": "", "title": name,
                 "url": "https://example.org/" + name,
                 "profile_pin": False, "folder": False}, **overrides)


def prepare(root, folder, local, extra=None):
    if os.name != "nt":
        key = root / "probe-cookie-key"
        key.write_bytes(secrets.token_bytes(32))
        key.chmod(0o600)
    session = {role: {"profile_id": role, "active": 0, "tabs": [{"title": "", "url": ""}]}
               for role in ("work", "personal")}
    session.update(active_workspace="work")
    session["work"]["pins"] = [pin(local)]
    if extra:
        session["extra_workspaces"] = [{"id": extra, "name": "Reading"}]
        session[extra] = {"profile_id": "personal", "active": 0,
                          "tabs": [{"title": "", "url": ""}],
                          "pins": [pin("books", folder=True, url=""), pin("chapter", parent_id="books")]}
    write_json(root / "ContentWorkspaceSession.json", session)
    write_json(root / "BookmarkSync.json", {"method": "folder", "device": str(uuid.uuid4()),
                                             "folder": str(folder)})


@contextmanager
def running(executable, root, panel="settings", theme="light"):
    log_path = root / "test.log"
    with log_path.open("wb") as log:
        process = subprocess.Popen([executable, "--zitter-content-workspace", "--zitter-automation",
                                    f"--zitter-content-workspace-theme={theme}",
                                    f"--zitter-open-panel={panel}", f"--zitter-content-workspace-root={root}"],
                                   stdout=log, stderr=log)
        try:
            channel = root / "automation.sock"
            if not wait(lambda: request(channel, {"cmd": "ping"}, 2).get("ok"), 30):
                raise AssertionError(log_path.read_text(errors="replace")[-3000:])
            yield channel
        finally:
            if process.poll() is None:
                if os.name == "nt":
                    # Chromium child processes can retain the log and profile files.
                    subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                                   capture_output=True, timeout=10)
                else:
                    process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()


def visible_window(channel, titles):
    windows = expect(request(channel, {"cmd": "windows"}), "windows")["windows"]
    return next((window["id"] for window in reversed(windows)
                 if window["visible"] and window["title"] in titles), None)


def click_control(channel, names, titles):
    def find():
        window = visible_window(channel, titles)
        if window:
            tree = request(channel, {"cmd": "tree", "window": window})
            for view in tree.get("views", []):
                if view["name"] in names:
                    return window, view["name"]
        return None

    target = wait(find, 15)
    assert target, f"Missing control {names}"
    window, name = target
    # Scene dialogs reject clicks immediately after their first paint.
    time.sleep(0.65)
    expect(request(channel, {"cmd": "click", "window": window, "name": name, "index": 0}), name)


def has_favicon(root, url):
    for database in (root / "workspace-work").rglob("Favicons"):
        try:
            # Chromium keeps the database locked while the app is running.
            # Read its committed test fixture without acquiring a second lock.
            with closing(sqlite3.connect(database.as_uri() + "?immutable=1", uri=True)) as db:
                if db.execute(
                    "SELECT 1 FROM icon_mapping JOIN favicon_bitmaps USING (icon_id) WHERE page_url = ?",
                    (url,),
                ).fetchone():
                    return True
        except sqlite3.OperationalError:
            continue
    return False


def verify_initial_import(executable, root, folder, fixture, seen_icon, replace):
    local_space = "space-" + str(uuid.uuid4())
    reading = "space-" + str(uuid.uuid4())
    prepare(root, folder, "local", extra=local_space)
    session_path = root / "ContentWorkspaceSession.json"
    session = read_json(session_path)
    local_tab = fixture + "/local-tab"
    session["work"]["tabs"] = [{"title": "", "url": local_tab}]
    if replace:
        session["active_workspace"] = local_space
        session["link_rules"] = {"example.com": local_space}
        session["removed_workspaces"] = {"personal": "personal", reading: "work"}
        del session["personal"]
    write_json(session_path, session)
    prefs_path = root / "BookmarkSync.json"
    prefs = read_json(prefs_path)
    prefs["import_pending"] = True
    write_json(prefs_path, prefs)

    remote_device = str(uuid.uuid4())
    empty = "space-" + str(uuid.uuid4())
    profile = "profile-" + str(uuid.uuid4())

    def record(**data):
        return {"clock": 1, "device": remote_device, **data}

    def space(name, position, owner, color, emoji, **pins):
        return {"": record(scope={"name": name, "profile": owner, "position": position,
                                  "color": color, "emoji": emoji}), **pins}

    remote = {
        "space/personal": space("Personal", 0, "personal", 0x334455, ""),
        f"space/{empty}": space("Empty", 1, "personal", 0x112244, ""),
        f"space/{reading}": space("Reading", 2, profile, 0x225588, "★"),
        "space/work": space("Research", 3, "work", 0x112233, "🔬",
                            second=record(pin=pin("second", url=fixture + "/second"), position=0),
                            first=record(pin=pin("first", url=fixture + "/first"), position=1)),
        "tabs/work": {"": record(scope={"name": "Research", "profile": "work",
                                         "tabs": [fixture + "/tab-two", fixture + "/tab-one"]})},
        f"profile/{profile}": {"": record(scope={"name": "Research profile", "profile": profile,
                                                "extensions": ["a" * 32]})},
    }
    shared = folder / "Zitter Bookmarks"
    shared.mkdir()
    original = shared / (remote_device + ".json")
    write_json(original, remote)

    seen_icon.clear()
    with running(executable, root, theme="dark" if replace else "light") as channel:
        chooser = {"Workspace sync preview", "Podgląd synchronizacji przestrzeni"}
        warning = {"Replace local sync data?", "Zastąpić lokalne dane synchronizacji?"}
        choose_replace = {"Replace local spaces, bookmarks, and tabs",
                          "Zastąp lokalne przestrzenie, zakładki i karty"}
        window = wait(lambda: visible_window(channel, chooser), 15)
        assert window, "Missing initial sync preview"
        tree = expect(request(channel, {"cmd": "tree", "window": window}), "preview")["views"]
        copy = "\n".join(view["name"] for view in tree)
        assert ("Open tabs: 2" in copy or "Otwarte karty: 2" in copy) and "Research" in copy, copy
        assert ("Spaces: 4" in copy or "Przestrzenie: 4" in copy), copy
        click_control(channel, choose_replace, chooser)
        assert len(list(shared.iterdir())) == 1, "Local changes uploaded before first import"
        click_control(channel, {"Continue", "Kontynuuj"}, chooser)
        if replace:
            # Approval applies to the copy already loaded, even if the provider
            # changes while the dialog is open or profiles are being created.
            write_json(original, {})
            click_control(channel, {"Replace local data", "Zastąp lokalne dane"}, warning)
        else:
            click_control(channel, {"Cancel", "Anuluj"}, warning)
            click_control(channel, {"Continue", "Kontynuuj"}, chooser)
        assert wait(lambda: not read_json(prefs_path).get("import_pending"), 30)
        assert seen_icon.wait(15), "Sync did not request a favicon for the incoming bookmarks"

        def deferred_tab_metadata():
            work = read_json(session_path)["work"]
            return (any(tab["url"] == fixture + "/tab-one" and
                        tab["title"] == "Synced article & notes"
                        for tab in work["tabs"]) and has_favicon(root, fixture + "/tab-one"))

        assert wait(deferred_tab_metadata, 30), "The dormant synced tab did not get its title and icon"
        sidebar = wait(lambda: visible_window(channel, {"Zitter — Tabs", "Zitter — Karty"}), 10)
        assert sidebar, "Missing sidebar after sync"
        assert wait(lambda: any(row["name"] == "Synced article & notes"
                                for row in request(channel, {"cmd": "tree", "window": sidebar}).get("views", [])), 10)

        def appearance_saved():
            path = root / "WorkspaceSettings.json"
            return path.exists() and read_json(path).get("workspace_emoji", {}).get(reading) == "★"

        assert wait(appearance_saved, 15)
        session = read_json(session_path)
        settings = read_json(root / "WorkspaceSettings.json")
        assert settings[reading].lower() == "#225588", settings
        assert settings["work"].lower() == "#112233", settings
        assert session["workspace_names"]["work"] == "Research"
        expected_spaces = {reading, empty} if replace else {reading, empty, local_space}
        assert {item["id"] for item in session["extra_workspaces"]} == expected_spaces
        if replace:
            assert session["removed_workspaces"] == {local_space: "personal"}
            assert session["active_workspace"] in {"personal", "work", reading, empty}
            assert "personal" in session and local_space not in session
            assert "link_rules" not in session
        assert [item["id"] for item in session["extra_profiles"]] == [profile]
        assert read_json(prefs_path)["workspace_order"] == ["personal", empty, reading, "work"]
        assert [item["id"] for item in session["work"]["pins"]] == (
            ["second", "first"] if replace else ["second", "first", "local"])
        tabs = [tab["url"] for tab in session["work"]["tabs"]]
        assert (local_tab in tabs) == (not replace), tabs
        assert [url for url in tabs if url.startswith(fixture + "/tab-")] == [
            fixture + "/tab-two", fixture + "/tab-one"], tabs
        assert read_json(original) == ({} if replace else remote)
        assert wait(device_index(root, folder).exists, 15)
    if replace:
        synced = {tab["url"]: tab["sync_id"] for tab in session["work"]["tabs"]
                  if tab["url"].startswith(fixture + "/tab-")}
        write_partition_fixture(folder, remote_device, "space/work", {
            "tabs2/work": {synced[fixture + "/tab-one"]: record(clock=50)}})
        with running(executable, root):
            def remote_close_applied():
                tabs = read_json(session_path)["work"]["tabs"]
                return [tab["url"] for tab in tabs if tab["url"].startswith(fixture + "/tab-")] == [
                    fixture + "/tab-two"]
            assert wait(remote_close_applied, 30), "A remote tab closure did not reach the workspace"
            assert local_space not in read_json(session_path)


def verify_pinned_tabs(executable, folder, first, second, fixture):
    session_name = "ContentWorkspaceSession.json"
    tabs = [
        {"title": "", "url": fixture + "/" + label, "sync_id": str(uuid.uuid4())}
        for label in ("workspace-pin", "profile-favorite", "ordinary-tab")
    ]
    # An independent tab at the same URL must survive the favorite's promotion.
    tabs[-1]["url"] = tabs[1]["url"]
    for root in (first, second):
        prepare(root, folder, "local")
        session = read_json(root / session_name)
        session["work"]["tabs"].extend(tabs)
        write_json(root / session_name, session)
        with running(executable, root):
            assert wait(lambda: len(read_json(root / "BookmarkSync.json")
                                    .get("snapshot", {}).get("tabs2/work", [])) == 3, 30)

    path = first / session_name
    session = read_json(path)
    session["work"]["pins"].append(pin("workspace-pin", url=tabs[0]["url"]))
    session["profile_favorites"] = {
        "work": [pin("profile-favorite", url=tabs[1]["url"], profile_pin=True)]
    }
    pin_by_tab = {tabs[0]["sync_id"]: "workspace-pin", tabs[1]["sync_id"]: "profile-favorite"}
    for tab in session["work"]["tabs"]:
        if tab.get("sync_id") in pin_by_tab:
            tab["pin"] = pin_by_tab[tab["sync_id"]]
    write_json(path, session)

    with running(executable, first):
        def promoted_tabs_removed_from_sync():
            synced = read_partition(device_index(first, folder), "space/work")["tabs2/work"]
            return all("tab" not in synced[tab["sync_id"]] for tab in tabs[:2])

        assert wait(promoted_tabs_removed_from_sync, 25)
        assert wait(lambda: len(read_json(first / "BookmarkSync.json")
                                .get("snapshot", {}).get("tabs2/work", [])) == 1, 15)
        assert {
            tab["sync_id"]: tab["pin"]
            for tab in read_json(path)["work"]["tabs"] if "pin" in tab
        } == pin_by_tab

    with running(executable, second):
        def pins_synced_without_duplicate_tabs():
            synced = read_json(second / session_name)
            return (
                "workspace-pin" in {item["id"] for item in synced["work"]["pins"]}
                and [item["id"] for item in synced.get("profile_favorites", {}).get("work", [])]
                == ["profile-favorite"]
                and [item["sync_id"] for item in synced["work"]["tabs"] if "sync_id" in item]
                == [tabs[-1]["sync_id"]]
            )

        assert wait(pins_synced_without_duplicate_tabs, 30)
    print("Open pinned pages and profile favorites synced as bookmarks and retired their old tab records.")


def verify_concurrent_tabs(executable, folder, first, second, receiver, fixture):
    prefix = fixture + "/concurrent-"
    session_name = "ContentWorkspaceSession.json"
    initial = [
        {"title": "", "url": prefix + suffix, "sync_id": str(uuid.uuid4())}
        for suffix in ("remove", "keep")
    ]

    def set_tabs(root, tabs):
        path = root / session_name
        session = read_json(path)
        session["work"]["tabs"] = tabs
        session["work"]["active"] = 0
        write_json(path, session)

    def tab_ids(root):
        tabs = read_json(root / session_name)["work"]["tabs"]
        return {tab["sync_id"] for tab in tabs if tab["url"].startswith(prefix)}

    def tab_by_id(root, identifier):
        tabs = read_json(root / session_name)["work"]["tabs"]
        return next((tab for tab in tabs if tab.get("sync_id") == identifier), {})

    for root in (first, second):
        prepare(root, folder, "local")
        set_tabs(root, initial)
        with running(executable, root):
            assert wait(lambda: device_index(root, folder).exists(), 30)
            assert wait(lambda: read_json(root / "BookmarkSync.json").get("snapshot"), 15)

    ref_a, ref_b = (device_index(root, folder) for root in (first, second))
    untouched = read_json(ref_b)["shards"]["space/personal"]
    if read_json(ref_a)["shards"]["space/personal"] != untouched:
        with running(executable, first):
            assert wait(lambda: read_json(ref_a)["shards"]["space/personal"] == untouched, 20)
    untouched_file = ref_b.parent / (untouched + ".json")
    untouched_mtime = untouched_file.stat().st_mtime_ns

    # Both devices edit their existing copy offline. Closing one tab on the
    # second device must survive the index shifts from the first device's edit.
    additions = [
        {"title": "", "url": prefix + label, "sync_id": str(uuid.uuid4())}
        for label in ("from-a", "from-b")
    ]
    navigated = {**initial[1], "url": prefix + "navigated", "custom_title": "Shared title"}
    set_tabs(first, [*initial, additions[0]])
    set_tabs(second, [navigated, additions[1]])
    expected = {tab["sync_id"] for tab in [initial[1], *additions]}
    for root, index, addition in ((first, ref_a, additions[0]), (second, ref_b, additions[1])):
        with running(executable, root):
            assert wait(lambda: addition["sync_id"] in read_partition(index, "space/work")[
                "tabs2/work"], 30)
            if root == second:
                assert wait(lambda: tab_ids(second) == expected, 30), tab_ids(second)
        assert read_json(index)["shards"]["space/personal"] == untouched
        assert untouched_file.stat().st_mtime_ns == untouched_mtime

    with running(executable, first):
        assert wait(lambda: tab_ids(first) == expected, 45), "First device did not reconcile its tab IDs"
        restored = tab_by_id(first, navigated["sync_id"])
        assert restored["url"] == navigated["url"]
        assert restored["custom_title"] == navigated["custom_title"]
    assert tab_ids(second) == expected

    # Publish an index whose workspace shard has not arrived yet. No import
    # should be offered and nothing should be written on the receiving device.
    prepare(receiver, folder, "local")
    set_tabs(receiver, [{"title": "", "url": ""}])
    receiver_session = receiver / session_name
    session = read_json(receiver_session)
    session["work"].pop("pins")
    write_json(receiver_session, session)
    prefs = receiver / "BookmarkSync.json"
    write_json(prefs, {**read_json(prefs), "import_pending": True})
    receiver_index = device_index(receiver, folder)
    absent = uuid.uuid4().hex * 2
    incomplete = shard_directory(folder) / f"index-{uuid.uuid4()}.json"
    write_json(incomplete, {"format": 2, "shards": {"space/work": absent}})
    chooser = {"Workspace sync preview", "Podgląd synchronizacji przestrzeni"}
    settings = {"Zitter — Ustawienia", "Zitter — Settings", "Zitter — Preferences"}
    corrupt = incomplete.parent / (absent + ".json")
    for missing in (True, False):
        if not missing:
            corrupt.write_text("{}", encoding="utf-8")
        with running(executable, receiver) as channel:
            click_control(channel, {"Hasła i profile", "Passwords and profiles"}, settings)
            window = visible_window(channel, settings)
            def paused():
                tree = request(channel, {"cmd": "tree", "window": window}).get("views", [])
                return any("Sync paused." in view["name"] or
                           "Synchronizacja wstrzymana." in view["name"] for view in tree)
            assert wait(paused, 10)
            assert not visible_window(channel, chooser)
            assert not receiver_index.exists() and read_json(prefs)["import_pending"]
            assert not tab_ids(receiver)
    incomplete.unlink()
    corrupt.unlink()
    with running(executable, receiver) as channel:
        assert wait(lambda: visible_window(channel, chooser), 15)
        assert not receiver_index.exists(), "A clean device published data before approval"
        click_control(channel, {"Continue", "Kontynuuj"}, chooser)
        assert wait(lambda: tab_ids(receiver) == expected, 30), tab_ids(receiver)
    print("Stable tab IDs merged offline edits. Unchanged shards were reused. "
          "Missing and corrupt files failed safely.")


def verify_concurrent_workspace_edits(executable, folder, first, second, fixture):
    first_device = "ffffffff-ffff-4fff-8fff-ffffffffffff"
    second_device = "11111111-1111-4111-8111-111111111111"
    session_name = "ContentWorkspaceSession.json"
    prefs_name = "BookmarkSync.json"
    settings_name = "WorkspaceSettings.json"
    bookmarks = [pin(label, url=fixture + "/" + label) for label in ("alpha", "beta")]

    def edit(root, pins, name=None, profile=None):
        state = read_json(root / session_name)
        state["work"]["pins"] = pins
        if name:
            state["workspace_names"] = {"work": name}
        if profile:
            state["work"]["profile_id"] = profile
            state["timeline_epochs"] = {"work": str(uuid.uuid4())}
        write_json(root / session_name, state)

    for root, device in ((first, first_device), (second, second_device)):
        prepare(root, folder, "alpha")
        edit(root, bookmarks)
        write_json(root / prefs_name, {**read_json(root / prefs_name), "device": device})
    with running(executable, first):
        assert wait(lambda: read_json(first / prefs_name).get("ledger"), 25)
    write_json(second / prefs_name, {**read_json(first / prefs_name), "device": second_device})

    edit(first, bookmarks[1:], name="Editorial")
    edit(second, bookmarks[:1], profile="personal")
    write_json(second / settings_name, {"work": "#123456"})
    with running(executable, first):
        assert wait(lambda: "pin" not in read_partition(
            device_index(first, folder), "space/work")["space/work"]["alpha"], 25)

    def reconciled(root):
        state = read_json(root / session_name)
        return (not state["work"].get("pins") and
                state.get("workspace_names", {}).get("work") == "Editorial" and
                state["work"]["profile_id"] == "personal" and
                read_json(root / settings_name).get("work", "").lower() == "#123456")

    with running(executable, second):
        assert wait(lambda: reconciled(second), 25)
    with running(executable, first):
        assert wait(lambda: reconciled(first), 25)
    print("Independent bookmark deletions, space appearance, name and profile changes merged.")


def verify_profile_copy(executable):
    """Only provenance crosses the wire. Each receiver uses its own files."""
    titles = {"Zitter — Profiles", "Zitter — Profile"}
    with temporary_workspace() as a, temporary_workspace() as b, tempfile.TemporaryDirectory() as shared:
        first, second, folder = map(lambda value: Path(value).resolve(), (a, b, shared))
        prepare(first, folder, "sender")
        prepare(second, folder, "receiver")
        with running(executable, first, panel="profiles") as channel:
            click_control(channel, {"Duplicate profile Work", "Duplikuj profil Work"}, titles)
            copies = wait(lambda: read_json(first / "ContentWorkspaceSession.json").get(
                "pending_profile_copies"), 15)
            assert copies
            target, = copies
            assert copies[target] == "work"
            key = "profile/" + target
            index = device_index(first, folder)
            assert wait(lambda: index.exists() and key in read_json(index)["shards"], 30)
            scope = read_partition(index, key)[key][""]["scope"]
            assert scope["copy_from"] == "work"
        with running(executable, second):
            assert wait(lambda: any(p["id"] == target and p.get("copy_state") == "new"
                                   for p in read_json(second / "ContentWorkspaceSession.json").get(
                                       "extra_profiles", [])), 30)
        (second / "workspace-work" / "only-here").write_text("receiver")
        with running(executable, second):
            assert (second / target / "only-here").read_text() == "receiver"

    with temporary_workspace() as tmp, tempfile.TemporaryDirectory() as shared:
        root, folder = Path(tmp).resolve(), Path(shared).resolve()
        target = "profile-" + str(uuid.uuid4())
        key = "profile/" + target
        peer = str(uuid.uuid4())
        prepare(root, folder, "local")
        session = root / "ContentWorkspaceSession.json"
        def metadata():
            return next((entry for entry in read_json(session).get("extra_profiles", [])
                         if entry["id"] == target), {})
        write_partition_fixture(folder, peer, key, {
            key: {"": {"clock": 1, "device": peer, "scope": {
                "profile": target, "name": "Copy", "extensions": [], "copy_from": "work",
            }}}})
        with running(executable, root):
            assert wait(lambda: metadata().get("copy_state") == "new", 25), metadata()
        data = read_json(session)
        item = next(p for p in data["extra_profiles"] if p["id"] == target)
        item["copy_from"] = "profile-" + str(uuid.uuid4())
        write_json(session, data)
        with running(executable, root):
            assert metadata().get("copy_state") == "new", "Missing source consumed the copy"
            assert not (root / target / "ProfileCopyComplete").exists()
        item["copy_from"] = "work"
        write_json(session, data)
        source = root / "workspace-work" / "local-copy-test"
        source.write_text("first")
        copied = root / target / source.name
        with running(executable, root):
            assert copied.read_text() == "first"
            assert metadata().get("copy_from") == "work" and "copy_state" not in metadata()
        source.write_text("second")
        with running(executable, root):
            assert copied.read_text() == "first", "Repeated sync overwrote local data"
        data = read_json(session)
        item = next(p for p in data["extra_profiles"] if p["id"] == target)
        # Simulate a destination created by a client that predates provenance.
        (root / target / "ProfileCopyComplete").unlink()
        item.pop("copy_from")
        write_json(session, data)
        with running(executable, root):
            assert wait(lambda: metadata().get("copy_state") == "review", 25), metadata()
            assert copied.read_text() == "first"
        with running(executable, root, panel="profiles") as channel:
            click_control(channel, {"Copy"}, titles)
            click_control(channel, {"Replace data", "Zastąp dane"},
                          {"Replace data in Copy?", "Zastąpić dane profilu Copy?"})
            assert wait(lambda: read_json(session).get("pending_profile_copies", {}).get(target)
                        == "work", 10)
        with running(executable, root):
            assert copied.read_text() == "second"
            assert "copy_state" not in metadata()
    print("Synchronized profile uses the local source once and protects existing profiles.")


def verify_sync_removal(executable, folder, first, second):
    profile = "profile-" + str(uuid.uuid4())
    space = "space-" + str(uuid.uuid4())
    session_name = "ContentWorkspaceSession.json"
    prefs_name = "BookmarkSync.json"
    shared = folder / "shared"
    shared.mkdir()
    peer = str(uuid.uuid4())
    write_partition_fixture(shared, peer, "profile/" + profile, {
        "profile/" + profile: {"": {"clock": 1, "device": peer, "scope": {
            "profile": profile, "name": "Unused Sync Profile", "extensions": [],
        }}}})
    for root in (first, second):
        prepare(root, shared, "keep", extra=space)
        session = read_json(root / session_name)
        session["active_workspace"] = space
        write_json(root / session_name, session)
        with running(executable, root):
            assert wait(lambda: read_json(root / prefs_name).get("ledger") and
                        any(item["id"] == profile for item in
                            read_json(root / session_name).get("extra_profiles", [])), 25)

    cloud_dialog = {"Remove from sync as well?", "Usunąć także z synchronizacji?"}
    cloud_checkbox = {"Also remove from the cloud", "Usuń również z chmury"}
    remove = {"Delete", "Remove", "Usuń"}
    disconnected = folder / "disconnected"
    shared.rename(disconnected)
    with running(executable, first, panel="remove", theme="dark") as channel:
        click_control(channel, {"Remove space", "Usuń przestrzeń"},
                      {"Remove space “Reading”?", "Usunąć przestrzeń „Reading”?"})
        click_control(channel, cloud_checkbox, cloud_dialog)
        click_control(channel, remove, cloud_dialog)
        assert wait(lambda: "space/" + space in read_json(first / session_name).get(
            "sync_deletions", {}), 25)
    assert space not in read_json(first / session_name)
    disconnected.rename(shared)

    with running(executable, first, panel="profiles") as channel:
        assert wait(lambda: "@deleted" in read_partition(
            device_index(first, shared), "space/" + space)["space/" + space], 25)
        titles = {"Zitter — Profiles", "Zitter — Profile"}
        click_control(channel, {"Delete profile Unused Sync Profile",
                                "Usuń profil Unused Sync Profile"}, titles)
        click_control(channel, {"Delete profile and data", "Usuń profil i dane"}, titles)
        click_control(channel, cloud_checkbox, cloud_dialog)
        click_control(channel, remove, cloud_dialog)
        assert wait(lambda: "@deleted" in read_partition(
            device_index(first, shared), "profile/" + profile)["profile/" + profile], 25)
    assert profile in read_json(first / session_name)["removed_profiles"]

    with running(executable, second):
        assert wait(lambda: space not in read_json(second / session_name), 25)
        assert wait(lambda: set(read_partition(device_index(second, shared), "profile/" + profile)[
            "profile/" + profile]) == {"@deleted"}, 25)
        assert any(item["id"] == profile for item in read_json(second / session_name)["extra_profiles"])
    print("Confirmed shared space and profile deletions survived an offline device returning.")


def verify_overflow(executable, folder, root):
    prepare(root, folder, "independent")
    peer = str(uuid.uuid4())
    tabs = {}
    for position in range(501):
        tab = str(uuid.uuid4())
        tabs[tab] = {"clock": 1, "device": peer, "position": position,
                     "tab": {"id": tab, "url": f"http://127.0.0.1:9/{position}"}}
    write_partition_fixture(folder, peer, "space/personal", {"tabs2/personal": tabs})
    with running(executable, root):
        index = wait(lambda: device_index(root, folder) if device_index(root, folder).exists()
                     else None, 25)
        assert index
        assert len(read_partition(index, "space/personal")["tabs2/personal"]) == 501
        assert "pin" in read_partition(index, "space/work")["space/work"]["independent"]
        assert wait(lambda: len(read_json(root / "ContentWorkspaceSession.json")[
            "personal"]["tabs"]) == 500, 25)
    print("Overflow remained in the shared copy while the other space continued syncing.")


def verify_local_batch(executable, folder, root, fixture, start, done):
    prepare(root, folder, "local")
    session_path = root / "ContentWorkspaceSession.json"
    session = read_json(session_path)
    session["work"]["tabs"] = [{"title": "", "url": fixture + "/batch"}]
    write_json(session_path, session)
    with running(executable, root, panel="sidebar"):
        assert wait(lambda: read_json(root / "BookmarkSync.json").get("ledger"), 15)
        index = device_index(root, folder)
        before = index.read_bytes()
        revisions = {before}
        start.set()
        # Sample the folder index while the page makes several same-document
        # navigations. Only the final URL should be published.
        def final_revision():
            data = index.read_bytes()
            revisions.add(data)
            partition = read_partition(index, "space/work")
            records = partition["tabs2/work"].values()
            return any(record.get("tab", {}).get("url", "") == fixture + "/batch#5"
                       for record in records)

        assert done.wait(8), "Fixture navigation burst did not finish"
        assert index.read_bytes() == before, "An intermediate edit was published"
        assert wait(final_revision, 8), "Local edits did not sync before the periodic check"
        assert len(revisions) == 2, "The navigation burst produced multiple publications"
    print("Five local navigation changes were published in one batch before the periodic check.")


def verify_first_imports(executable):
    seen_icon = threading.Event()
    start_batch = threading.Event()
    batch_done = threading.Event()

    class Fixture(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/synced-favicon.png":
                body = base64.b64decode(
                    "iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAHUlEQVR4nGOUKbv2n4ECwESJ5l"
                    "EDRg0YNWAwGQAAAJACh9zWzYwAAAAASUVORK5CYII=")
                mime = "image/png"
                seen_icon.set()
            elif self.path == "/tab-one":
                body = (b'<!doctype html><!-- <title>Wrong</title> -->'
                        b'<title>Synced article &amp; notes</title>'
                        b'<link rel="icon" href="/synced-favicon.png">')
                mime = "text/html"
            elif self.path == "/batch":
                body = b"""<!doctype html><title>Batch fixture</title><script>
                fetch('/start-batch').then(() => {
                  for (let i = 1; i <= 5; i++) {
                    setTimeout(() => {
                      location.hash = i;
                      if (i === 5) fetch('/batch-done');
                    }, i * 120);
                  }
                });
                </script>"""
                mime = "text/html"
            elif self.path == "/start-batch":
                start_batch.wait(15)
                body = b""
                mime = "text/plain"
            elif self.path == "/batch-done":
                batch_done.set()
                body = b""
                mime = "text/plain"
            elif self.path in ("/first", "/second"):
                body = b'<!doctype html><link rel="icon" href="/synced-favicon.png">'
                mime = "text/html"
            else:
                body = b'<!doctype html><title>Local tab</title>'
                mime = "text/html"
            self.send_response(200)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(("127.0.0.1", 0), Fixture) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            fixture = f"http://127.0.0.1:{server.server_port}"
            with tempfile.TemporaryDirectory() as shared, temporary_workspace() as root:
                verify_local_batch(executable, Path(shared).resolve(), Path(root).resolve(),
                                   fixture, start_batch, batch_done)
            with (tempfile.TemporaryDirectory() as shared,
                  temporary_workspace() as first,
                  temporary_workspace() as second):
                verify_pinned_tabs(executable, Path(shared).resolve(), Path(first).resolve(),
                                   Path(second).resolve(), fixture)
            for replace in (False, True):
                with (temporary_workspace() as root,
                      tempfile.TemporaryDirectory() as shared):
                    verify_initial_import(executable, Path(root).resolve(), Path(shared).resolve(),
                                          fixture, seen_icon, replace)
            with (tempfile.TemporaryDirectory() as shared,
                  temporary_workspace() as first,
                  temporary_workspace() as second,
                  temporary_workspace() as receiver):
                verify_concurrent_tabs(executable, Path(shared).resolve(), Path(first).resolve(),
                                       Path(second).resolve(), Path(receiver).resolve(), fixture)
            with (tempfile.TemporaryDirectory() as shared,
                  temporary_workspace() as first,
                  temporary_workspace() as second):
                verify_concurrent_workspace_edits(
                    executable, Path(shared).resolve(), Path(first).resolve(),
                    Path(second).resolve(), fixture)
            with (tempfile.TemporaryDirectory() as shared,
                  temporary_workspace() as first,
                  temporary_workspace() as second):
                verify_sync_removal(executable, Path(shared).resolve(),
                                    Path(first).resolve(), Path(second).resolve())
            with tempfile.TemporaryDirectory() as shared, temporary_workspace() as root:
                verify_overflow(executable, Path(shared).resolve(), Path(root).resolve())
        finally:
            server.shutdown()
            thread.join()
    print("First import and ongoing sync passed replacement, bookmark and tab order, remote tab closure, "
          "workspace appearance, and titles and favicons on dormant tabs.")


def verify_pinned_tab_names(executable):
    """An open pin's name, kept on its tab by sessions before 0.26.4, syncs."""
    session_name = "ContentWorkspaceSession.json"
    with (temporary_workspace() as a,
          temporary_workspace() as b,
          tempfile.TemporaryDirectory() as shared):
        first, second, folder = map(lambda p: Path(p).resolve(), (a, b, shared))
        prepare(first, folder, "named")
        prepare(second, folder, "other")
        path = first / session_name
        session = read_json(path)
        session["work"]["tabs"] = [{"title": "", "url": pin("named")["url"], "pin": "named",
                                    "custom_title": "Legacy name"}]
        write_json(path, session)

        def first_pin(root, identifier):
            pins = read_json(root / session_name)["work"].get("pins", [])
            return next((item for item in pins if item["id"] == identifier), {})

        with running(executable, first):
            def published():
                record = read_partition(device_index(first, folder), "space/work")[
                    "space/work"].get("named", {})
                return record.get("pin", {}).get("custom_title") == "Legacy name"
            assert wait(published, 45), "The open pin's name did not reach the sync folder"
            assert wait(lambda: first_pin(first, "named").get("custom_title") == "Legacy name", 15)
            tab = read_json(path)["work"]["tabs"][0]
            assert tab.get("pin") == "named" and "custom_title" not in tab, tab
        with running(executable, second):
            assert wait(lambda: first_pin(second, "named").get("custom_title") == "Legacy name",
                        45), "The second device did not receive the pin's name"
    print("Bookmark sync moved an open pin's legacy tab name to its pin and synced it.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path, nargs="?", default=ROOT / "build/ZitterContentLab.app")
    parser.add_argument("--profile-copy-only", action="store_true")
    args = parse_probe_args(parser, __file__)
    app = args.app.resolve(strict=True)
    executable = app
    if app.is_dir():
        executable = app / "Contents/MacOS" / plistlib.loads(
            (app / "Contents/Info.plist").read_bytes())["CFBundleExecutable"]
    verify_profile_copy(executable)
    if args.profile_copy_only:
        return
    with (temporary_workspace() as a,
          temporary_workspace() as b,
          tempfile.TemporaryDirectory() as shared):
        first, second, folder = map(lambda p: Path(p).resolve(), (a, b, shared))
        verify_pinned_tab_names(executable)
        extra = "space-" + str(uuid.uuid4())
        prepare(first, folder, "first", extra)
        prepare(second, folder, "second")
        def ids(root):
            return {item["id"] for item in read_json(root / "ContentWorkspaceSession.json")["work"]["pins"]}

        with running(executable, first):
            assert wait(device_index(first, folder).exists, 30)
        with running(executable, second):
            assert wait(lambda: ids(second) == {"first", "second"}, 45)
            pins = read_json(second / "ContentWorkspaceSession.json")[extra]["pins"]
            assert [p["id"] for p in pins] == ["books", "chapter"]
            assert pins[1]["parent_id"] == "books"

        # Remove the local bookmark while offline, then reconnect both devices.
        path = second / "ContentWorkspaceSession.json"
        session = read_json(path)
        session["work"]["pins"] = [p for p in session["work"]["pins"] if p["id"] != "first"]
        write_json(path, session)
        with running(executable, second):
            def deletion_published():
                return "pin" not in read_partition(device_index(second, folder), "space/work")[
                    "space/work"].get("first", {"pin": {}})
            assert wait(deletion_published, 45)
        with running(executable, first) as channel:
            assert wait(lambda: ids(first) == {"second"}, 45)
            def settings():
                windows = expect(request(channel, {"cmd": "windows"}), "settings")["windows"]
                return next((w["id"] for w in windows if w["visible"] and w["title"] in
                            {"Zitter — Ustawienia", "Zitter — Settings", "Zitter — Preferences"}), None)
            window = wait(settings, 15)
            assert window, "Settings did not open"
            def click(names):
                def find():
                    tree = expect(request(channel, {"cmd": "tree", "window": window}), "tree")
                    return next((view["name"] for view in tree["views"] if view["name"] in names), None)
                name = wait(find, 10)
                assert name, f"Missing control {names}"
                expect(request(channel, {"cmd": "click", "name": name, "window": window}), name)
            click({"Hasła i profile", "Passwords and profiles"})
            device = str(uuid.uuid4())
            write_partition_fixture(folder, device, "space/work", {
                "space/work": {"manual": {"clock": 100, "device": device,
                                          "pin": pin("manual"), "position": 0}}})
            assert "manual" not in ids(first)
            sync_now = {"Synchronizuj teraz", "Sync now"}
            local_index = device_index(first, folder)
            index_before = local_index.read_bytes()
            session_path = first / "ContentWorkspaceSession.json"
            backup = session_path.with_suffix(".backup")
            session_path.replace(backup)
            # Block the atomic session write without changing the in-memory workspace.
            session_path.mkdir()
            try:
                click(sync_now)
                failure = {
                    "Brak szyfrowania. Wyłącz synchronizację i połącz ponownie. "
                    "Nie udało się zapisać sesji. Synchronizacja nie została uruchomiona.",
                    "Unencrypted. Turn sync off and reconnect to enable encryption. "
                    "Could not save the session. Sync did not start.",
                }

                def save_failed():
                    tree = expect(request(channel, {"cmd": "tree", "window": window}), "tree")
                    return any(view["name"] in failure for view in tree["views"])

                assert wait(save_failed, 8), "Sync now did not report the save failure"
                assert local_index.read_bytes() == index_before, "Sync published changes after a failed save"
            finally:
                session_path.rmdir()
                backup.replace(session_path)

            click(sync_now)
            assert wait(lambda: "manual" in ids(first), 8), "Sync now did not import a remote bookmark"
            click({"Wyłącz synchronizację", "Turn off sync"})
            assert wait(lambda: not read_json(first / "BookmarkSync.json").get("method"), 10)
            assert ids(first) == {"second", "manual"}
            assert len(list(shard_directory(folder).glob("index-*.json"))) == 3
    print("Folder sync passed first merge, custom workspace, nested pins, offline deletion, manual sync and disable.")
    verify_first_imports(executable)


if __name__ == "__main__":
    main()
