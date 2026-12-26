"""Windows file page for the independent background LAN receiver."""

from __future__ import annotations

import json
import queue
import socket
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

from focus_sync import ROOT
from file_catalog import file_type, normalize_roots, scan
from lan_discovery import LanDiscovery, Peer
from receive_account_transfer import receive_file, received_folder
from send_account_transfer import send_file
from quick_transfer_service import STATE


SETTINGS = ROOT / "transfer-settings.json"
TARGETS = {"小注同学": 18765, "手机输入法": 18766, "电脑输入法": 18767}


class QuickTransferPage(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("专注输入法 · 文件快传")
        self.geometry("900x680")
        self.events = queue.Queue()
        self.listener = None
        self.next_state_read = 0.0
        self.service_status = None
        self.paths = []
        self.catalog = []
        self.visible_catalog = []
        self.catalog_query = tk.StringVar()
        self.catalog_type = tk.StringVar(value="全部")
        self.selected = None
        self.online: dict[str, Peer] = {}
        self.online_choice = tk.StringVar()
        self.host = tk.StringVar()
        self.target = tk.StringVar(value="小注同学")
        self.status = tk.StringVar(value="准备接收")
        try:
            saved = json.loads(SETTINGS.read_text(encoding="utf-8"))
        except (FileNotFoundError, ValueError):
            saved = {}
        self.ask_before_receive = tk.BooleanVar(value=bool(saved.get("confirmReceive", False)))
        self.catalog_roots = tk.StringVar(value="\n".join(saved.get("catalogRoots", [])))
        self.confirm_receive = self.ask_before_receive.get()
        self._build()
        self.refresh_files()
        if self.catalog_roots.get():
            self._scan_catalog()
        self.after(100, self._poll_events)
        self.protocol("WM_DELETE_WINDOW", self._close)
        self.discovery = None

    def _build(self):
        frame = ttk.Frame(self, padding=16)
        frame.pack(fill="both", expand=True)
        ttk.Label(frame, text="电脑资料", font=("Segoe UI", 18)).pack(anchor="w")
        ttk.Label(frame, text="每行一个盘符或文件夹；仅扫描这里设置的位置。").pack(anchor="w")
        self.roots_editor = tk.Text(frame, height=3)
        self.roots_editor.pack(fill="x", pady=(6, 4))
        self.roots_editor.insert("1.0", self.catalog_roots.get())
        ttk.Button(frame, text="保存并扫描", command=self._scan_catalog).pack(anchor="w")
        filters = ttk.Frame(frame)
        filters.pack(fill="x", pady=(12, 4))
        ttk.Entry(filters, textvariable=self.catalog_query).pack(side="left", fill="x", expand=True)
        self.catalog_query.trace_add("write", lambda *_: self._render_catalog())
        ttk.Combobox(filters, textvariable=self.catalog_type, state="readonly", width=12,
                     values=["全部", "PDF", "文档", "图片", "音频", "视频", "压缩包", "其他"]).pack(side="left", padx=8)
        self.catalog_type.trace_add("write", lambda *_: self._render_catalog())
        self.catalog_list = tk.Listbox(frame, height=11)
        self.catalog_list.pack(fill="both", expand=True)
        self.catalog_list.bind("<<ListboxSelect>>", self._select_catalog)
        self.catalog_status = tk.StringVar(value="设置目录后保存并扫描")
        ttk.Label(frame, textvariable=self.catalog_status).pack(anchor="w", pady=(3, 10))
        ttk.Label(frame, text="本机文件", font=("Segoe UI", 16)).pack(anchor="w")
        ttk.Label(frame, text="只显示本机已接收文件；发送时也可选择电脑上的其他文件。")\
            .pack(anchor="w", pady=(4, 10))
        ttk.Label(frame, text="已关联的在线设备").pack(anchor="w")
        self.online_combo = ttk.Combobox(frame, textvariable=self.online_choice,
                                         state="readonly")
        self.online_combo.pack(fill="x", pady=(2, 8))
        self.online_combo.bind("<<ComboboxSelected>>", self._select_online)
        self.file_list = tk.Listbox(frame, height=5)
        self.file_list.pack(fill="both", expand=True)
        self.file_list.bind("<<ListboxSelect>>", self._select_received)
        ttk.Button(frame, text="选择文件", command=self._choose_file).pack(anchor="w", pady=8)
        self.chosen_label = ttk.Label(frame, text="尚未选择待发送文件")
        self.chosen_label.pack(anchor="w")
        options = ttk.Frame(frame)
        options.pack(fill="x", pady=(12, 4))
        ttk.Label(options, text="目标地址").pack(side="left")
        ttk.Entry(options, textvariable=self.host, width=20).pack(side="left", padx=8)
        ttk.Combobox(options, textvariable=self.target, values=list(TARGETS),
                     state="readonly", width=14).pack(side="left")
        ttk.Button(options, text="发送", command=self._send).pack(side="left", padx=8)
        ttk.Checkbutton(frame, text="接收文件前逐次确认", variable=self.ask_before_receive,
                        command=self._save_settings).pack(anchor="w", pady=8)
        ttk.Label(frame, textvariable=self.status, wraplength=580).pack(anchor="w", pady=8)

    def _save_settings(self):
        self.confirm_receive = self.ask_before_receive.get()
        SETTINGS.parent.mkdir(parents=True, exist_ok=True)
        SETTINGS.write_text(json.dumps({"confirmReceive": self.confirm_receive,
                                        "catalogRoots": self.catalog_roots.get().splitlines()}, ensure_ascii=False),
                            encoding="utf-8")

    def _scan_catalog(self):
        try:
            roots = normalize_roots(self.roots_editor.get("1.0", "end"))
        except ValueError as error:
            self.catalog_status.set(str(error))
            return
        self.catalog_roots.set("\n".join(map(str, roots)))
        self._save_settings()
        self.catalog_status.set("正在扫描…")
        def work():
            files, errors = scan(roots)
            self.events.put(("catalog", (files, errors)))
        threading.Thread(target=work, daemon=True).start()

    def _render_catalog(self):
        query = self.catalog_query.get().casefold().strip()
        kind = self.catalog_type.get()
        self.visible_catalog = [p for p in self.catalog if
                                (kind == "全部" or file_type(p) == kind) and
                                (not query or query in p.name.casefold() or query in str(p.parent).casefold())]
        self.catalog_list.delete(0, tk.END)
        for path in self.visible_catalog[:1000]:
            self.catalog_list.insert(tk.END, f"{path.name}  ·  {file_type(path)}  ·  {path.parent}")
        self.catalog_status.set(f"共 {len(self.catalog)} 个文件；当前匹配 {len(self.visible_catalog)} 个，显示前 1000 个")

    def _select_catalog(self, _event):
        selection = self.catalog_list.curselection()
        if selection and selection[0] < len(self.visible_catalog):
            self.selected = self.visible_catalog[selection[0]]
            self.chosen_label.config(text=f"待发送：{self.selected.name}")

    def refresh_files(self):
        self.paths = sorted((p for p in received_folder().iterdir() if p.is_file() and
                             not p.name.endswith(".part")), key=lambda p: p.name.lower())
        self.file_list.delete(0, tk.END)
        for path in self.paths:
            self.file_list.insert(tk.END, f"{path.name}    {path.stat().st_size} 字节")

    def _select_received(self, _event):
        selection = self.file_list.curselection()
        if selection:
            self.selected = self.paths[selection[0]]
            self.chosen_label.config(text=f"待发送：{self.selected.name}")

    def _choose_file(self):
        path = filedialog.askopenfilename(title="选择要发送的文件")
        if path:
            self.selected = Path(path)
            self.chosen_label.config(text=f"待发送：{self.selected.name}")

    def _select_online(self, _event):
        peer = self.online.get(self.online_choice.get())
        if peer is not None:
            self.host.set(peer.host)
            self.target.set({"xiaozhu": "小注同学", "android-ime": "手机输入法",
                             "windows-ime": "电脑输入法"}[peer.kind])

    def _send(self):
        source = self.selected
        address = self.host.get().strip()
        if source is None or not source.is_file() or not address:
            self.status.set("请选择文件并填写目标设备的局域网地址")
            return
        port = TARGETS[self.target.get()]
        self.status.set(f"正在发送 {source.name}…")

        def work():
            try:
                send_file(address, source, port)
                self.events.put(("status", f"已发送 {source.name}，接收端已校验"))
            except Exception as error:
                self.events.put(("status", f"发送失败：{error}"))

        threading.Thread(target=work, daemon=True).start()

    def _confirm(self, device: str, name: str, size: int) -> bool:
        if not self.confirm_receive:
            return True
        reply = queue.Queue(maxsize=1)
        self.events.put(("confirm", (device, name, size, reply)))
        try:
            return reply.get(timeout=55)
        except queue.Empty:
            return False

    def _receive_loop(self):
        try:
            with socket.socket() as listener:
                listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                listener.bind(("0.0.0.0", 18767))
                listener.listen(4)
                self.listener = listener
                self.events.put(("status", "等待局域网文件（端口 18767）"))
                while True:
                    client, _ = listener.accept()
                    threading.Thread(target=self._handle_client, args=(client,), daemon=True).start()
        except OSError as error:
            self.events.put(("status", f"接收服务未启动：{error}"))

    def _handle_client(self, client):
        try:
            with client:
                file = receive_file(client, confirm=self._confirm)
            self.events.put(("received", file.name))
        except Exception as error:
            self.events.put(("status", f"接收失败：{error}"))

    def _poll_events(self):
        if time.monotonic() >= self.next_state_read:
            self.next_state_read = time.monotonic() + 1
            try:
                state = json.loads(STATE.read_text(encoding="utf-8"))
                if state.get("status") != self.service_status:
                    self.service_status = state.get("status")
                    self.status.set(self.service_status or "等待局域网文件")
                    self.refresh_files()
                peers = [Peer(item["id"], item["kind"], item["host"], item["port"],
                              time.monotonic()) for item in state.get("peers", [])]
                self.events.put(("peers", peers))
            except (FileNotFoundError, ValueError, KeyError, TypeError):
                self.status.set("后台接收服务未运行，请重新登录或启动快传服务")
        while True:
            try:
                kind, value = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "status":
                self.status.set(value)
            elif kind == "received":
                self.status.set(f"已接收 {value}，校验通过")
                self.refresh_files()
            elif kind == "catalog":
                self.catalog, errors = value
                self._render_catalog()
                if errors:
                    self.catalog_status.set(self.catalog_status.get() + f"；{len(errors)} 个位置无法读取")
            elif kind == "confirm":
                device, name, size, reply = value
                allowed = messagebox.askyesno("接收文件", f"设备 {device} 发送 {name}（{size} 字节）。接收吗？")
                reply.put(allowed)
            elif kind == "peers":
                if isinstance(value, Exception):
                    self.status.set(f"设备发现失败：{value}")
                else:
                    self.online = {
                        f"{ {'xiaozhu': '小注同学', 'android-ime': '手机输入法', 'windows-ime': '电脑输入法'}[peer.kind] } · {peer.host} · {peer.device_id[-6:]}": peer
                        for peer in value
                    }
                    self.online_combo["values"] = list(self.online)
                    if self.online_choice.get() not in self.online:
                        self.online_choice.set("")
        self.after(100, self._poll_events)

    def _close(self):
        self.destroy()


if __name__ == "__main__":
    import sys
    if "--service" in sys.argv:
        from quick_transfer_service import main
        main()
    else:
        from file_page_web import run
        run()
