"""GTK 4 + libadwaita interface (works with Debian 12's GTK 4.8 / libadwaita 1.2 in ChromeOS Linux)."""

import json
import os
import subprocess
import threading
import time

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, GLib, Gtk  # noqa: E402

from . import APP_ID, VERSION  # noqa: E402
from .client import AgentError  # noqa: E402
from .fsops import join as join_path  # noqa: E402

PERM_LABELS = [("files.read", "Browse & download"), ("files.write", "Upload & edit"), ("files.delete", "Delete")]


def fmt_bytes(n: int) -> str:
    n = float(n or 0)
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if n < 1024 or unit == "TB":
            return f"{n:.0f} {unit}" if unit == "B" or n >= 100 else f"{n:.1f} {unit}"
        n /= 1024
    return ""


def fmt_ago(ms) -> str:
    if not ms:
        return "never"
    s = int(time.time() - ms / 1000)
    if s < 10:
        return "just now"
    if s < 60:
        return f"{s}s ago"
    if s < 3600:
        return f"{s // 60} min ago"
    if s < 86400:
        return f"{s // 3600} h ago"
    return f"{s // 86400} d ago"


def mkrow(cls, title: str = "", subtitle: str = "", **kw):
    """Adw rows render Pango markup; escape so names like "Photos & videos" show as typed."""
    r = cls(**kw)
    r.set_title(GLib.markup_escape_text(title or ""))
    if subtitle:
        r.set_subtitle(GLib.markup_escape_text(subtitle))
    return r


def run_bg(fn, done=None):
    """Runs fn() on a worker thread; calls done(result, error) on the GTK thread."""
    def work():
        try:
            r, e = fn(), None
        except Exception as ex:  # surfaced to the user as a toast
            r, e = None, ex
        if done:
            GLib.idle_add(lambda: (done(r, e), False)[1])
    threading.Thread(target=work, daemon=True).start()


def icon_button(icon: str, tooltip: str, cb, css=None) -> Gtk.Button:
    b = Gtk.Button(icon_name=icon, tooltip_text=tooltip, valign=Gtk.Align.CENTER)
    b.add_css_class("flat")
    if css:
        b.add_css_class(css)
    b.connect("clicked", lambda *_: cb())
    return b


def text_button(label: str, cb, css=None) -> Gtk.Button:
    b = Gtk.Button(label=label, valign=Gtk.Align.CENTER)
    if css:
        b.add_css_class(css)
    b.connect("clicked", lambda *_: cb())
    return b


class Window(Adw.ApplicationWindow):
    def __init__(self, app, core):
        super().__init__(application=app, title="CloudAx", default_width=980, default_height=720)
        self.core = core
        self.browse = None  # {"deviceId", "folderId", "folderName", "path"}
        self._sigs: dict = {}
        self._pending = False

        self.toasts = Adw.ToastOverlay()
        self.outer = Gtk.Stack(transition_type=Gtk.StackTransitionType.SLIDE_LEFT_RIGHT)
        self.toasts.set_child(self.outer)
        self.set_content(self.toasts)

        # ---- main view: header + view stack
        main = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.stack = Adw.ViewStack()
        header = Adw.HeaderBar()
        switcher = Adw.ViewSwitcherTitle(stack=self.stack, title="CloudAx")
        header.set_title_widget(switcher)
        main.append(header)
        main.append(self.stack)
        bar = Adw.ViewSwitcherBar(stack=self.stack)
        switcher.connect("notify::title-visible", lambda s, *_: bar.set_reveal(s.get_title_visible()))
        main.append(bar)

        self.devices_page = Adw.PreferencesPage()
        self.share_page = Adw.PreferencesPage()
        self.about_page = Adw.PreferencesPage()
        self.stack.add_titled_with_icon(self.devices_page, "devices", "Devices", "computer-symbolic")
        self.stack.add_titled_with_icon(self.share_page, "share", "Share", "folder-publicshare-symbolic")
        self.stack.add_titled_with_icon(self.about_page, "about", "This device", "security-high-symbolic")
        self.outer.add_named(main, "main")

        # ---- folder view (a paired device's shared folder)
        files = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        fh = Adw.HeaderBar()
        self.files_title = Adw.WindowTitle()
        fh.set_title_widget(self.files_title)
        fh.pack_start(icon_button("go-previous-symbolic", "Back", self.close_folder))
        self.btn_refresh = icon_button("view-refresh-symbolic", "Refresh", self.load_folder)
        self.btn_mkdir = icon_button("folder-new-symbolic", "New folder", self.new_folder)
        self.btn_upload = text_button("Upload", self.upload, "suggested-action")
        fh.pack_end(self.btn_refresh)
        fh.pack_end(self.btn_mkdir)
        fh.pack_end(self.btn_upload)
        files.append(fh)
        self.files_page = Adw.PreferencesPage()
        files.append(self.files_page)
        self.outer.add_named(files, "files")
        self.files_group = None
        self.files_note = None

        self.build_about()
        core.listeners.append(self.schedule_refresh)
        GLib.timeout_add_seconds(1, self.tick)
        self.refresh()
        # Developer aid: render each tab to PNG (used for automated UI checks; off unless the variable is set).
        snap_dir = os.environ.get("CLOUDAX_SNAPSHOT_DIR")
        if snap_dir:
            pages = ["devices", "share", "about"]

            def snap():
                if not pages:
                    return False
                name = pages[0]
                if self.stack.get_visible_child_name() != name:
                    self.stack.set_visible_child_name(name)
                    return True  # render first, capture on the next tick
                pages.pop(0)
                self.save_png(os.path.join(snap_dir, f"{name}.png"))
                return bool(pages)
            GLib.timeout_add(1500, snap)

    def save_png(self, path: str) -> None:
        w, h = self.get_width(), self.get_height()
        snapshot = Gtk.Snapshot()
        Gtk.WidgetPaintable.new(self).snapshot(snapshot, w, h)
        node = snapshot.to_node()
        if node:
            self.get_native().get_renderer().render_texture(node, None).save_to_png(path)

    # ------------------------------------------------------------ helpers
    def toast(self, msg: str) -> None:
        self.toasts.add_toast(Adw.Toast(title=GLib.markup_escape_text(msg), timeout=4))

    def schedule_refresh(self) -> None:  # called from any thread
        if not self._pending:
            self._pending = True
            GLib.idle_add(self._do_refresh)

    def _do_refresh(self):
        self._pending = False
        self.refresh()
        return False

    def changed(self, key: str, state) -> bool:
        sig = json.dumps(state, sort_keys=True, default=str)
        if self._sigs.get(key) == sig:
            return False
        self._sigs[key] = sig
        return True

    @staticmethod
    def clear(page: Adw.PreferencesPage, groups: list) -> None:
        for g in groups:
            page.remove(g)
        groups.clear()

    def ask(self, heading: str, body: str, placeholder: str, ok: str, cb, initial: str = "") -> None:
        d = Adw.MessageDialog(transient_for=self, heading=heading, body=body)
        entry = Gtk.Entry(placeholder_text=placeholder, text=initial, activates_default=True)
        d.set_extra_child(entry)
        d.add_response("cancel", "Cancel")
        d.add_response("ok", ok)
        d.set_response_appearance("ok", Adw.ResponseAppearance.SUGGESTED)
        d.set_default_response("ok")
        d.connect("response", lambda _d, r: cb(entry.get_text().strip()) if r == "ok" and entry.get_text().strip() else None)
        d.present()

    def confirm(self, heading: str, body: str, ok: str, cb) -> None:
        d = Adw.MessageDialog(transient_for=self, heading=heading, body=body)
        d.add_response("cancel", "Cancel")
        d.add_response("ok", ok)
        d.set_response_appearance("ok", Adw.ResponseAppearance.DESTRUCTIVE)
        d.connect("response", lambda _d, r: cb() if r == "ok" else None)
        d.present()

    def tick(self) -> bool:
        code = self.core.store.code
        if code and hasattr(self, "code_row"):
            left = max(0, int(code["expires"] - time.time()))
            self.code_row.set_subtitle(f"Expires in {left // 60}:{left % 60:02d} · single use")
            if left == 0:
                self.core.store.cancel_code()
        return True

    def refresh(self) -> None:
        self.build_devices()
        self.build_share()
        if self.browse:
            self.refresh_transfers_in_folder()

    # ------------------------------------------------------------ Devices tab
    def build_devices(self) -> None:
        core = self.core
        remotes = core.store.get("remotes")
        status = {k: {kk: vv for kk, vv in v.items() if kk not in ("lastSeen", "latency")} for k, v in core.status.items()}
        peers = [{k: p[k] for k in ("id", "name", "platform", "ip", "tlsPort", "fingerprint")} for p in core.discovery.snapshot()]
        transfers = [{k: t.get(k) for k in ("id", "name", "state", "done", "total", "error", "upload", "device")} for t in core.transfers[:6]]
        if not self.changed("devices", [remotes, status, peers, transfers]):
            return
        groups = getattr(self, "_dev_groups", [])
        self.clear(self.devices_page, groups)
        self._dev_groups = groups

        g = Adw.PreferencesGroup(title="Paired devices", description="PCs and phones whose shared folders this Chromebox can open.")
        g.set_header_suffix(text_button("Pair by address", lambda: self.pair_flow(None)))
        if not remotes:
            g.add(mkrow(Adw.ActionRow, title="No devices yet",
                                subtitle="On your PC open CloudAx → Pairing (or Share on your phone), then use “Pair by address”."))
        for r in remotes:
            s = core.status.get(r["deviceId"], {})
            if not s.get("checked"):
                sub = "Checking…"
            elif s.get("revoked"):
                sub = "Access removed on that device"
            elif s.get("online"):
                sub = f"Online · {s.get('latency') or '—'} ms · {s.get('os', '')}"
            else:
                sub = f"Offline · {s.get('error') or ''}"
            row = mkrow(Adw.ExpanderRow, title=r["name"], subtitle=sub)
            row.add_prefix(Gtk.Image(icon_name="phone-symbolic" if r.get("platform") == "android" else "computer-symbolic"))
            row.set_expanded(bool(s.get("online")))
            for f in s.get("folders", []) if s.get("online") and not s.get("revoked") else []:
                fr = mkrow(Adw.ActionRow, title=f["name"], subtitle="Read-only" if f.get("readOnly") else "")
                fr.add_prefix(Gtk.Image(icon_name="folder-symbolic"))
                ob = text_button("Open", lambda r=r, f=f: self.open_folder(r["deviceId"], f["id"], f["name"]), "suggested-action")
                ob.set_sensitive("files.read" in s.get("perms", []))
                fr.add_suffix(ob)
                row.add_row(fr)
            rm = mkrow(Adw.ActionRow, title="Fingerprint", subtitle=r["fingerprint"])
            rm.add_suffix(text_button("Remove", lambda r=r: self.confirm(f"Remove {r['name']}?",
                                                                       "This Chromebox forgets it and gives up its access.", "Remove",
                                                                       lambda: core.forget(r["deviceId"])), "destructive-action"))
            row.add_row(rm)
            g.add(row)
        self.devices_page.add(g)
        groups.append(g)

        paired = {r["deviceId"] for r in remotes}
        found = [p for p in peers if p["id"] not in paired and p["platform"] in ("windows", "android", "chromeos")]
        g2 = Adw.PreferencesGroup(title="On this network")
        if not found:
            g2.set_description("Nothing found. In ChromeOS's Linux, devices on Wi-Fi usually aren't discovered automatically — use “Pair by address”.")
        for p in found:
            row = mkrow(Adw.ActionRow, title=p["name"],
                                subtitle=f"{p['ip']} · " + ("ready to pair" if p["tlsPort"] else "network access is off on that device"))
            b = text_button("Pair", lambda p=p: self.pair_flow(p))
            b.set_sensitive(bool(p["tlsPort"]))
            row.add_suffix(b)
            g2.add(row)
        self.devices_page.add(g2)
        groups.append(g2)

        if core.transfers:
            g3 = Adw.PreferencesGroup(title="Transfers")
            for t in core.transfers[:6]:
                g3.add(self.transfer_row(t))
            self.devices_page.add(g3)
            groups.append(g3)

    def transfer_row(self, t: dict) -> Adw.ActionRow:
        state = {"running": f"{fmt_bytes(t['done'])} of {fmt_bytes(t.get('total', 0))}",
                 "done": "Sent · verified by the device" if t["upload"] else "Saved to Downloads/CloudAx",
                 "canceled": "Canceled"}.get(t["state"], f"Failed: {t.get('error')}")
        row = mkrow(Adw.ActionRow, title=t["name"],
                            subtitle=("To " if t["upload"] else "From ") + t["device"] + " · " + state)
        row.add_prefix(Gtk.Image(icon_name="go-up-symbolic" if t["upload"] else "go-down-symbolic"))
        if t["state"] == "running":
            bar = Gtk.ProgressBar(valign=Gtk.Align.CENTER, fraction=(t["done"] / t["total"]) if t.get("total") else 0)
            bar.set_size_request(120, -1)
            row.add_suffix(bar)
            row.add_suffix(icon_button("process-stop-symbolic", "Cancel", lambda t=t: t.update(cancel=True)))
        elif t["state"] == "done" and t.get("savedTo"):
            row.add_suffix(icon_button("folder-open-symbolic", "Show in folder",
                                       lambda p=t["savedTo"]: subprocess.Popen(["xdg-open", os.path.dirname(p)])))
        return row

    def pair_flow(self, peer) -> None:
        core = self.core

        def with_address(host, port, fingerprint, name):
            def probe():
                info, seen = core.probe(host, port)
                if fingerprint and seen != fingerprint:
                    raise AgentError("The device at that address presented a different key than it announced.")
                return info, seen

            def probed(res, err):
                if err:
                    return self.toast(str(err))
                info, seen = res
                self.ask(f"Pair with {info.get('name') or name}",
                         f"Key: {seen}\n\nCheck that this matches the device (PC: Overview page · phone: Share tab), "
                         "then enter the pairing code shown there.",
                         "XXXX-XXXX", "Pair",
                         lambda code: run_bg(lambda: core.pair(host, port, seen, code),
                                             lambda r, e: self.toast(str(e) if e else f"Paired with {r['name']}")))
            run_bg(probe, probed)

        if peer:
            return with_address(peer["ip"], peer["tlsPort"], peer["fingerprint"], peer["name"])

        def parse(text):
            t = text.replace("https://", "").strip().strip("/")
            host, _, port = t.rpartition(":") if t.count(":") == 1 else (t, "", "")
            return (host or t), int(port or 47102)
        self.ask("Pair by address", "Enter the address shown in CloudAx on the PC (Settings → Allow phones and devices on this network) "
                 "or on the phone (Share), e.g. 192.168.1.15:47102.", "192.168.1.15:47102", "Next",
                 lambda text: with_address(*parse(text), "", ""))

    # ------------------------------------------------------------ folder view
    def open_folder(self, device_id, folder_id, folder_name, path="/") -> None:
        self.browse = {"deviceId": device_id, "folderId": folder_id, "folderName": folder_name, "path": path}
        self.outer.set_visible_child_name("files")
        self.load_folder()

    def close_folder(self) -> None:
        self.browse = None
        self.outer.set_visible_child_name("main")

    def load_folder(self) -> None:
        b = dict(self.browse or {})
        if not b:
            return
        link = self.core.link(b["deviceId"])
        if not link:
            return self.close_folder()
        s = self.core.status.get(b["deviceId"], {})
        ro = next((f.get("readOnly") for f in s.get("folders", []) if f["id"] == b["folderId"]), False)
        can_w = "files.write" in s.get("perms", []) and not ro
        self.can_delete = "files.delete" in s.get("perms", []) and not ro
        self.btn_upload.set_sensitive(can_w)
        self.btn_mkdir.set_sensitive(can_w)
        self.files_title.set_title(b["folderName"])
        self.files_title.set_subtitle(f"{link['name']} · {b['path']}")
        run_bg(lambda: self.core.remote(link).list(b["folderId"], b["path"]),
               lambda entries, err: self.show_entries(b, entries, err, can_w))

    def show_entries(self, b, entries, err, can_w) -> None:
        if self.browse != b:
            return  # navigated away meanwhile
        for g in (self.files_group, self.files_note, getattr(self, "files_transfers", None)):
            if g:
                self.files_page.remove(g)
        self.files_transfers = None
        note = Adw.PreferencesGroup()
        if err:
            note.set_description(f"⚠ {err}")
        elif not can_w or not self.can_delete:
            note.set_description("Some actions are off. Allow them for this Chromebox on that device (PC: Connected apps · phone: Share).")
        self.files_note = note
        self.files_page.add(note)
        g = Adw.PreferencesGroup()
        if b["path"] != "/":
            up = b["path"].rsplit("/", 1)[0] or "/"
            row = mkrow(Adw.ActionRow, title="..", subtitle="Up one level", activatable=True)
            row.add_prefix(Gtk.Image(icon_name="go-up-symbolic"))
            row.connect("activated", lambda *_: self.open_folder(b["deviceId"], b["folderId"], b["folderName"], up))
            g.add(row)
        for e in sorted(entries or [], key=lambda e: (e["kind"] != "dir", e["name"].lower())):
            is_dir = e["kind"] == "dir"
            meta = ("Folder" if is_dir else fmt_bytes(e["size"])) + " · " + fmt_ago(e.get("modified"))
            row = mkrow(Adw.ActionRow, title=e["name"], subtitle=meta, activatable=is_dir)
            row.add_prefix(Gtk.Image(icon_name="folder-symbolic" if is_dir else "text-x-generic-symbolic"))
            if is_dir:
                row.connect("activated", lambda *_, e=e: self.open_folder(b["deviceId"], b["folderId"], b["folderName"],
                                                                          join_path(b["path"], e["name"])))
            else:
                row.add_suffix(icon_button("folder-download-symbolic", "Download to Downloads/CloudAx",
                                           lambda e=e: (self.core.download(b["deviceId"], b["folderId"], join_path(b["path"], e["name"]),
                                                                           e["name"], e["size"]), self.toast(f"Downloading {e['name']}"))))
            rn = icon_button("document-edit-symbolic", "Rename", lambda e=e: self.rename(e))
            rn.set_sensitive(can_w)
            row.add_suffix(rn)
            dl = icon_button("user-trash-symbolic", "Delete", lambda e=e: self.delete(e))
            dl.set_sensitive(self.can_delete)
            row.add_suffix(dl)
            g.add(row)
        if not entries and not err:
            g.set_description("This folder is empty.")
        self.files_group = g
        self.files_page.add(g)
        self.refresh_transfers_in_folder()

    def refresh_transfers_in_folder(self) -> None:
        state = [{k: t.get(k) for k in ("id", "state", "done")} for t in self.core.transfers[:4]]
        if not self.changed("folder-transfers", state):
            return
        if getattr(self, "files_transfers", None):
            self.files_page.remove(self.files_transfers)
            self.files_transfers = None
        if self.core.transfers:
            g = Adw.PreferencesGroup(title="Transfers")
            for t in self.core.transfers[:4]:
                g.add(self.transfer_row(t))
            self.files_transfers = g
            self.files_page.add(g)

    def _op(self, fn, ok_msg):
        b = dict(self.browse)
        link = self.core.link(b["deviceId"])
        run_bg(lambda: fn(self.core.remote(link), b), lambda r, e: (self.toast(str(e) if e else ok_msg), self.load_folder()))

    def new_folder(self) -> None:
        self.ask("New folder", "Name of the new folder:", "Folder name", "Create",
                 lambda name: self._op(lambda c, b: c.mkdir(b["folderId"], b["path"], name), "Folder created"))

    def rename(self, e) -> None:
        self.ask("Rename", "", "New name", "Rename",
                 lambda name: self._op(lambda c, b: c.rename(b["folderId"], join_path(b["path"], e["name"]), name), "Renamed"), e["name"])

    def delete(self, e) -> None:
        self.confirm(f"Delete {e['name']}?", "It is deleted on the other device (PC: Recycle Bin · phone: permanently).", "Delete",
                     lambda: self._op(lambda c, b: c.delete(b["folderId"], join_path(b["path"], e["name"])), "Deleted"))

    def upload(self) -> None:
        chooser = Gtk.FileChooserNative(title="Choose files to send", transient_for=self, action=Gtk.FileChooserAction.OPEN,
                                        select_multiple=True, accept_label="Send")
        b = dict(self.browse)

        def done(dlg, resp):
            if resp == Gtk.ResponseType.ACCEPT:
                files = dlg.get_files()
                for i in range(files.get_n_items()):
                    path = files.get_item(i).get_path()
                    if path and os.path.isfile(path):
                        self.core.upload(b["deviceId"], b["folderId"], b["path"], path, done_cb=lambda: GLib.idle_add(self.load_folder))
                self.toast("Uploading — see Transfers")
            dlg.destroy()
        chooser.connect("response", done)
        chooser.show()
        self._chooser = chooser  # keep a reference while open

    # ------------------------------------------------------------ Share tab
    def build_share(self) -> None:
        core, store = self.core, self.core.store
        state = [store.get("sharing"), store.get("dirs"), [{k: c[k] for k in ("id", "name", "permissions")} for c in store.get("clients")],
                 (store.code or {}).get("code"), core.agent.port, core.agent.error]
        if not self.changed("share", state):
            return
        groups = getattr(self, "_share_groups", [])
        self.clear(self.share_page, groups)
        self._share_groups = groups

        g = Adw.PreferencesGroup()
        row = mkrow(Adw.ActionRow, title="Share folders from this Chromebox")
        if not store.get("sharing"):
            row.set_subtitle("Off. Paired devices can't open anything here.")
        elif core.agent.error:
            row.set_subtitle(GLib.markup_escape_text(f"Couldn't start: {core.agent.error}"))
        else:
            row.set_subtitle(f"On · port {core.agent.port} · while CloudAx is open")
        sw = Gtk.Switch(active=bool(store.get("sharing")), valign=Gtk.Align.CENTER)
        sw.connect("notify::active", lambda s, *_: core.set_sharing(s.get_active()))
        row.add_suffix(sw)
        row.set_activatable_widget(sw)
        g.add(row)
        self.share_page.add(g)
        groups.append(g)

        how = Adw.PreferencesGroup(title="Let other devices reach this Chromebox")
        how.set_description(f"ChromeOS keeps Linux apps behind its own network. Once:\n"
                            f"1. Open ChromeOS Settings → About ChromeOS → Developers → Linux development environment → Port forwarding.\n"
                            f"2. Add TCP port {core.agent.port or store.get('port')} and turn it on.\n"
                            f"3. Other devices then pair with the Chromebox's Wi-Fi address (ChromeOS Settings → Network) and that port.")
        self.share_page.add(how)
        groups.append(how)

        g2 = Adw.PreferencesGroup(title="Shared folders",
                                  description="Only these are reachable. To share ChromeOS folders (Downloads, Drive), right-click them in the "
                                              "Files app → Share with Linux; they appear under /mnt/chromeos.")
        g2.set_header_suffix(text_button("Add folder", self.add_folder))
        for d in store.get("dirs"):
            r = mkrow(Adw.ActionRow, title=d["name"], subtitle=d["path"])
            r.add_prefix(Gtk.Image(icon_name="folder-symbolic"))
            ro = Gtk.Switch(active=bool(d.get("readOnly")), valign=Gtk.Align.CENTER, tooltip_text="Read-only")
            ro.connect("notify::active", lambda s, *_, d=d: store.update_dir(d["id"], readOnly=s.get_active()))
            r.add_suffix(Gtk.Label(label="Read-only", css_classes=["dim-label"]))
            r.add_suffix(ro)
            r.add_suffix(icon_button("list-remove-symbolic", "Stop sharing", lambda d=d: store.remove_dir(d["id"])))
            g2.add(r)
        self.share_page.add(g2)
        groups.append(g2)

        g3 = Adw.PreferencesGroup(title="Pair a device with this Chromebox")
        code = store.code
        if code:
            self.code_row = mkrow(Adw.ActionRow, title=f"{code['code'][:4]}-{code['code'][4:]}")
            self.code_row.add_css_class("property")
            self.code_row.add_suffix(text_button("Cancel", store.cancel_code))
            g3.add(self.code_row)
            self.tick()
        else:
            r = mkrow(Adw.ActionRow, title="Create a one-time code", subtitle="Enter it on the PC (Phones & devices → Pair) or the phone (Pair a PC).")
            b = text_button("Create pairing code", store.new_code, "suggested-action")
            b.set_sensitive(bool(store.get("sharing")) and bool(core.agent.port))
            r.add_suffix(b)
            g3.add(r)
        fp = mkrow(Adw.ActionRow, title="This Chromebox's key", subtitle=core.identity.fingerprint)
        fp.set_subtitle_selectable(True)
        g3.add(fp)
        self.share_page.add(g3)
        groups.append(g3)

        g4 = Adw.PreferencesGroup(title="Devices that can open this Chromebox")
        clients = store.get("clients")
        if not clients:
            g4.set_description("None yet.")
        for c in clients:
            er = mkrow(Adw.ExpanderRow, title=c["name"], subtitle=f"Paired {fmt_ago(c['pairedAt'])} · last active {fmt_ago(c['lastSeen'])}")
            for key, label in PERM_LABELS:
                pr = mkrow(Adw.ActionRow, title=label)
                s = Gtk.Switch(active=key in c["permissions"], valign=Gtk.Align.CENTER)
                s.connect("notify::active", lambda sw, *_, c=c, key=key: store.set_permission(c["id"], key, sw.get_active()))
                pr.add_suffix(s)
                pr.set_activatable_widget(s)
                er.add_row(pr)
            rv = mkrow(Adw.ActionRow, title="Key", subtitle=c.get("fingerprint", ""))
            rv.add_suffix(text_button("Revoke", lambda c=c: self.confirm(f"Revoke {c['name']}?", "It loses access immediately.", "Revoke",
                                                                       lambda: store.remove_client(c["id"])), "destructive-action"))
            er.add_row(rv)
            g4.add(er)
        self.share_page.add(g4)
        groups.append(g4)

    def add_folder(self) -> None:
        chooser = Gtk.FileChooserNative(title="Choose a folder to share", transient_for=self, action=Gtk.FileChooserAction.SELECT_FOLDER,
                                        accept_label="Share")

        def done(dlg, resp):
            if resp == Gtk.ResponseType.ACCEPT and dlg.get_file():
                path = dlg.get_file().get_path()
                if path in ("/", os.path.expanduser("~")):
                    self.toast("Choose a folder, not your whole home or the root.")
                else:
                    self.core.store.add_dir(path)
                    self.core.log(f"Shared {path}")
            dlg.destroy()
        chooser.connect("response", done)
        chooser.show()
        self._chooser = chooser

    # ------------------------------------------------------------ This device tab
    def build_about(self) -> None:
        core = self.core
        g = Adw.PreferencesGroup(title="This device")
        name = Adw.EntryRow(title="Device name", text=core.store.get("deviceName"), show_apply_button=True)
        name.connect("apply", lambda r: (core.store.set("deviceName", r.get_text().strip() or "Chromebox"), self.toast("Name saved")))
        g.add(name)
        fp = mkrow(Adw.ActionRow, title="Key fingerprint", subtitle=core.identity.fingerprint)
        fp.set_subtitle_selectable(True)
        g.add(fp)
        g.add(mkrow(Adw.ActionRow, title="CloudAx for ChromeOS", subtitle=f"Version {VERSION} · protocol v1"))
        self.about_page.add(g)
        how = Adw.PreferencesGroup(title="How CloudAx connects")
        how.set_description("Devices talk directly over your network — nothing goes through a cloud server. Connections are encrypted "
                            "(TLS) and pinned to each device's key. The key is stored in this Linux environment "
                            "(~/.local/share/cloudax, readable only by you).")
        self.about_page.add(how)


class App(Adw.Application):
    def __init__(self, core):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.DEFAULT_FLAGS)
        self.core = core
        self.win = None

    def do_activate(self):
        if not self.win:
            self.win = Window(self, self.core)
        self.win.present()

    def do_shutdown(self):
        self.core.stop()
        Adw.Application.do_shutdown(self)
