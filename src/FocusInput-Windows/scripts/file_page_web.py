"""Local web UI for the Windows quick transfer menu item."""

from __future__ import annotations

import json
import os
import secrets
import sys
import threading
import ctypes
import time
from urllib.request import Request, urlopen
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

from file_catalog import file_type, normalize_roots, scan
from focus_sync import ROOT
from quick_transfer_service import STATE
from send_account_transfer import send_file


SETTINGS = ROOT / "transfer-settings.json"
PORTS = {"xiaozhu": 18765, "android-ime": 18766, "windows-ime": 18767}


def settings() -> dict:
    try:
        return json.loads(SETTINGS.read_text(encoding="utf-8"))
    except (FileNotFoundError, ValueError):
        return {}


class Catalog:
    def __init__(self):
        self.paths: list[Path] = []
        self.errors: list[str] = []
        self.scanning = False
        self.lock = threading.Lock()

    def start(self, roots: list[Path]) -> None:
        with self.lock:
            self.scanning = True
        def work():
            paths, errors = scan(roots)
            with self.lock:
                self.paths, self.errors, self.scanning = paths, errors, False
        threading.Thread(target=work, daemon=True).start()

    def results(self, query: str, kind: str) -> dict:
        with self.lock:
            matches = [(index, path) for index, path in enumerate(self.paths)
                       if (kind == "全部" or file_type(path) == kind)
                       and (not query or query.casefold() in str(path).casefold())]
            return {"scanning": self.scanning, "total": len(self.paths),
                    "matched": len(matches), "errors": len(self.errors),
                    "items": [{"id": index, "name": path.name, "path": str(path),
                               "type": file_type(path)} for index, path in matches[:500]]}

    def path(self, index: int) -> Path:
        with self.lock:
            return self.paths[index]


def run() -> None:
    from focus_sync import ensure_transfer_service
    ensure_transfer_service()
    page = sys.argv[sys.argv.index('--page') + 1] if '--page' in sys.argv else 'files'
    allowed_pages = {'files', 'sync', 'settings', 'about', 'help', 'toolbar'}
    if page not in allowed_pages:
        page = 'files'
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateMutexW.argtypes = [ctypes.c_void_p, ctypes.c_bool, ctypes.c_wchar_p]
    kernel.CreateMutexW.restype = ctypes.c_void_p
    kernel.CloseHandle.argtypes = [ctypes.c_void_p]
    handle = kernel.CreateMutexW(None, False, 'Local\\FocusInputManagementWindow')
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error())
    existing = ctypes.get_last_error() == 183
    endpoint = ROOT / 'management-window.json'
    if existing:
        try:
            for attempt in range(30):
                try:
                    address = json.loads(endpoint.read_text(encoding='utf-8'))
                    request = Request(address['url'] + 'api/navigate',
                        data=json.dumps({'page': page}).encode('utf-8'),
                        headers={'X-Page-Token': address['token'], 'Content-Type': 'application/json'})
                    with urlopen(request, timeout=1) as response:
                        if response.status == 200:
                            return
                except (OSError, ValueError):
                    time.sleep(.1)
            raise RuntimeError('专注输入法窗口尚未响应，请稍后重试')
        finally:
            kernel.CloseHandle(handle)
    window = None
    pending_page = page
    catalog = Catalog()
    saved = settings()
    try:
        roots = normalize_roots("\n".join(saved.get("catalogRoots", [])))
    except ValueError:
        roots = []
    if roots:
        catalog.start(roots)
    token = secrets.token_urlsafe(24)
    html = (Path(getattr(sys, "_MEIPASS", Path(__file__).parent)) / "file_page.html").read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def reply(self, status: int, value: dict) -> None:
            body = json.dumps(value, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def authorized(self) -> bool:
            return self.headers.get("X-Page-Token") == token

        def do_GET(self) -> None:
            route = urlsplit(self.path).path
            if route == "/" and self.path.endswith(token):
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(html)))
                self.end_headers()
                self.wfile.write(html)
                return
            if not self.authorized():
                self.reply(403, {"error": "拒绝访问"})
                return
            if route == "/api/state":
                try:
                    service = json.loads(STATE.read_text(encoding="utf-8"))
                except (FileNotFoundError, ValueError):
                    service = {}
                from receive_account_transfer import received_folder
                received = [{"name": p.name, "path": str(p)} for p in received_folder().iterdir()
                            if p.is_file() and not p.name.endswith(".part")]
                self.reply(200, {"roots": settings().get("catalogRoots", []), "service": service,
                                 "received": received})
            elif route == '/api/sync-state':
                from focus_sync import TOKEN, ACCOUNT, KNOWLEDGE
                summary = ('账号：' + ('已配对' if TOKEN.is_file() else '尚未配对') +
                    '。学习记录：' + ('已下载账号快照' if ACCOUNT.is_file() else '暂无账号快照') +
                    '。知识词库：' + ('已有本机索引' if KNOWLEDGE.is_file() else '暂无本机索引') +
                    '。成熟词库学习状态见下方；旧Core快照不会自动迁入。')
                self.reply(200, {'summary': summary})
            elif route == '/api/mature-state':
                try:
                    from urllib.parse import parse_qs
                    import focus_sync, mature_learning_sync
                    query=parse_qs(urlsplit(self.path).query).get('q',[''])[0]
                    self.reply(200,mature_learning_sync.state(focus_sync,query))
                except Exception:
                    self.reply(503,{'error':'学习词库尚未就绪，请检查输入法版本后重试'})
            elif route == "/api/files":
                from urllib.parse import parse_qs
                args = parse_qs(urlsplit(self.path).query)
                self.reply(200, catalog.results(args.get("q", [""])[0], args.get("type", ["全部"])[0]))
            else:
                self.reply(404, {"error": "页面不存在"})

        def do_POST(self) -> None:
            nonlocal pending_page
            if not self.authorized():
                self.reply(403, {"error": "拒绝访问"})
                return
            try:
                length = int(self.headers.get("Content-Length", "0"))
                if length > 65536:
                    raise ValueError("请求过大")
                data = json.loads(self.rfile.read(length))
                route = urlsplit(self.path).path
                if route == '/api/navigate':
                    requested = data.get('page', 'files')
                    if requested not in allowed_pages:
                        raise ValueError('未知页面')
                    pending_page = requested
                    if window is not None:
                        window.show()
                        window.restore()
                        window.evaluate_js('navigate(' + json.dumps(requested) + ')')
                    self.reply(200, {'ok': True})
                elif route == "/api/roots":
                    roots = normalize_roots(data.get("roots", ""))
                    saved = settings()
                    saved["catalogRoots"] = list(map(str, roots))
                    SETTINGS.parent.mkdir(parents=True, exist_ok=True)
                    SETTINGS.write_text(json.dumps(saved, ensure_ascii=False), encoding="utf-8")
                    catalog.start(roots)
                    self.reply(200, {"ok": True})
                elif route == "/api/send":
                    peer = data["peer"]
                    service = json.loads(STATE.read_text(encoding="utf-8"))
                    online = next((p for p in service.get("peers", []) if p.get("id") == peer), None)
                    if not online or online.get("kind") not in PORTS:
                        raise ValueError("目标设备不在线")
                    path = catalog.path(int(data["id"]))
                    if not path.is_file():
                        raise ValueError("源文件已不存在")
                    send_file(online["host"], path, PORTS[online["kind"]])
                    self.reply(200, {"ok": True, "name": path.name})
                elif route == "/api/open-settings":
                    ROOT.mkdir(parents=True, exist_ok=True)
                    os.startfile(ROOT)
                    self.reply(200, {"ok": True})
                elif route in ('/api/mature-sync','/api/mature-delete','/api/mature-settings'):
                    import focus_sync, mature_learning_sync
                    if route == '/api/mature-sync':
                        mature_learning_sync.sync(focus_sync,focus_sync.refreshed_token())
                    elif route == '/api/mature-delete':
                        word,reading=data.get('word'),data.get('reading')
                        if not isinstance(word,str) or not isinstance(reading,str):raise ValueError('词条格式错误')
                        mature_learning_sync.local_native(focus_sync).forget(word,reading)
                    else:
                        for field,path in [('syncEnabled',ROOT/'mature-sync-disabled'),('learningEnabled',ROOT/'mature-test-v1/mature-local/learning-disabled')]:
                            if field in data:
                                if type(data[field]) is not bool:raise ValueError('设置格式错误')
                                if data[field]:path.unlink(missing_ok=True)
                                else:focus_sync.write_atomic(path,b'disabled\n')
                    self.reply(200,{'ok':True})
                else:
                    self.reply(404, {"error": "接口不存在"})
            except (ValueError, KeyError, IndexError, OSError) as error:
                self.reply(400, {"error": str(error)})
            except Exception:
                self.reply(503, {"error":"词库操作未完成，已保留本机数据，请重试"})

        def log_message(self, _format: str, *_args) -> None:
            pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    url = f"http://127.0.0.1:{server.server_port}/?{token}"
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        import webview
        window = webview.create_window("专注输入法", url, width=1100, height=800,
                              min_size=(760, 560), background_color="#f7f7f5")
        window.events.loaded += lambda: window.evaluate_js('navigate(' + json.dumps(pending_page) + ')')
        ROOT.mkdir(parents=True, exist_ok=True)
        endpoint.write_text(json.dumps({'url': f'http://127.0.0.1:{server.server_port}/', 'token': token}), encoding='utf-8')
        webview.start(gui="edgechromium", private_mode=True)
    finally:
        server.shutdown()
        endpoint.unlink(missing_ok=True)
        kernel.CloseHandle(handle)


if __name__ == "__main__":
    run()
