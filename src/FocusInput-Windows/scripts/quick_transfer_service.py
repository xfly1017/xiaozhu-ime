"""Per-user background LAN receiver; the Windows file page is only a viewer."""

from __future__ import annotations

import json
import faulthandler
import ctypes
from ctypes import wintypes
import os
import queue
import socket
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import messagebox

from focus_sync import ROOT
from lan_discovery import LanDiscovery, Peer
from receive_account_transfer import receive_file
from clipboard_sync import ClipboardSync


SETTINGS = ROOT / "transfer-settings.json"
STATE = ROOT / "transfer-service-state.json"


class QuickTransferService:
    def __init__(self):
        self.events: queue.Queue = queue.Queue()
        self.root = tk.Tk()
        self.root.withdraw()
        self.root.wm_attributes("-toolwindow", True)
        self.running = True
        self.status = "正在启动接收服务"
        self.peers: list[Peer] = []
        self.listener: socket.socket | None = None
        self.discovery: LanDiscovery | None = None
        self.clipboard: ClipboardSync | None = None
        self.clipboard_error: str | None = None
        self.last_state_write = 0.0
        self.confirming = False
        self.dumped = False

    def write_state(self):
        ROOT.mkdir(parents=True, exist_ok=True)
        state = {"status": self.status, "updatedAt": time.time(), "pid": os.getpid(), "confirming": self.confirming,
                 "clipboard": self.clipboard.health() if self.clipboard else {"lastErrorType": self.clipboard_error},
                 "peers": [{"id": p.device_id, "kind": p.kind, "host": p.host,
                            "port": p.port} for p in self.peers]}
        temporary = STATE.with_suffix(".tmp")
        temporary.write_text(json.dumps(state, ensure_ascii=False), encoding="utf-8")
        os.replace(temporary, STATE)
        self.last_state_write = time.monotonic()

    def confirm(self, device: str, name: str, size: int) -> bool:
        try:
            setting = json.loads(SETTINGS.read_text(encoding="utf-8"))
            if not setting.get("confirmReceive", False):
                return True
        except (FileNotFoundError, ValueError):
            return True
        answer: queue.Queue[bool] = queue.Queue(maxsize=1)
        self.events.put(("confirm", (device, name, size, answer)))
        try:
            return answer.get(timeout=55)
        except queue.Empty:
            return False

    def receive_loop(self):
        try:
            with socket.socket() as server:
                server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                server.bind(("0.0.0.0", 18767))
                server.listen(4)
                self.listener = server
                self.events.put(("status", "等待局域网文件"))
                while self.running:
                    client, _ = server.accept()
                    threading.Thread(target=self.handle_client, args=(client,), daemon=True).start()
        except OSError as error:
            self.events.put(("status", f"接收服务未启动：{error}"))

    def handle_client(self, client: socket.socket):
        try:
            with client:
                saved = receive_file(client, confirm=self.confirm)
            self.events.put(("status", f"已接收 {saved.name}，校验通过"))
        except Exception as error:
            self.events.put(("status", f"接收失败：{error}"))

    def poll(self):
        changed = False
        while True:
            try:
                kind, value = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "status":
                self.status = value
                changed = True
            elif kind == "peers":
                if isinstance(value, Exception):
                    self.status = f"设备发现失败：{value}"
                else:
                    self.peers = value
                changed = True
            elif kind == "confirm":
                device, name, size, answer = value
                self.confirming = True
                self.write_state()
                try:
                    answer.put(messagebox.askyesno("接收文件", f"设备 {device} 发送 {name}（{size} 字节）。接收吗？"))
                finally:
                    self.confirming = False
                    self.write_state()
        if changed or time.monotonic() - self.last_state_write >= 5:
            self.write_state()
        if self.running:
            self.root.after(100, self.poll)

    def monitor(self):
        while self.running:
            time.sleep(15)
            if self.last_state_write and not self.confirming and time.monotonic() - self.last_state_write > 90:
                if not self.dumped:
                    try:
                        with (ROOT / "transfer-service-stacks.log").open("w", encoding="utf-8") as output:
                            faulthandler.dump_traceback(file=output, all_threads=True)
                        self.dumped = True
                    except OSError:
                        pass
            else:
                self.dumped = False

    def run(self):
        self.write_state()
        threading.Thread(target=self.monitor, daemon=True).start()
        try:
            sequence = ctypes.WinDLL("user32").GetClipboardSequenceNumber
            sequence.argtypes = []
            sequence.restype = wintypes.DWORD
            self.clipboard = ClipboardSync(self.root, lambda: self.peers, sequence=sequence)
            self.clipboard.start()
        except Exception as error:
            self.clipboard_error = type(error).__name__
        threading.Thread(target=self.receive_loop, daemon=True).start()
        try:
            self.discovery = LanDiscovery(lambda peers: self.events.put(("peers", peers)))
            self.discovery.start()
        except Exception as error:
            self.events.put(("status", f"设备发现未启动：{error}"))
        self.root.after(100, self.poll)
        self.root.mainloop()


def main():
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR]
    kernel.CreateMutexW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = kernel.CreateMutexW(None, False, "Local\\FocusInputQuickTransferService")
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error())
    if ctypes.get_last_error() == 183:
        kernel.CloseHandle(handle)
        return
    try:
        QuickTransferService().run()
    finally:
        kernel.CloseHandle(handle)


if __name__ == "__main__":
    main()
