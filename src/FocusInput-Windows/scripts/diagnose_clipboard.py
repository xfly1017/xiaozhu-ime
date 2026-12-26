"""Read-only clipboard diagnostics. Never print text, tokens, IDs or key material."""
import argparse
import ctypes
from ctypes import wintypes
import base64
import json
import subprocess
import time
import tkinter as tk
from xml.etree import ElementTree as ET

from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from focus_sync import ROOT, config, refreshed_token, request, transfer_encryption_key


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--android', metavar='SERIAL')
    args = parser.parse_args()
    window = tk.Tk(); window.withdraw()
    try:
        try:
            value = window.clipboard_get()
        except tk.TclError:
            value = None
        print('windows', {'has_text': bool(value), 'characters': len(value or ''),
                          'numeric': bool(value and value.isascii() and value.isdigit())})
        user = ctypes.WinDLL('user32')
        user.GetClipboardOwner.restype = wintypes.HWND
        user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
        owner = user.GetClipboardOwner()
        owner_pid = wintypes.DWORD()
        if owner:
            user.GetWindowThreadProcessId(owner, ctypes.byref(owner_pid))
        print('clipboard_owner', {'pid': owner_pid.value, 'unicode_available': bool(user.IsClipboardFormatAvailable(13))})
        try:
            state = json.loads((ROOT / 'transfer-service-state.json').read_text(encoding='utf-8'))
            print('receiver', {'heartbeat_age_seconds': round(time.time() - state.get('updatedAt', 0)),
                  'peer_kinds': [peer.get('kind') for peer in state.get('peers', [])],
                  'clipboard': state.get('clipboard')})
        except Exception as error:
            print('receiver_error_type', type(error).__name__)
        try:
            _, response = request('GET', '/ime/sync/v1/clipboard', refreshed_token())
            message = response.get('message')
            print('relay', {'message_present': bool(message)})
            if message:
                blob = message['blob']
                sealed = base64.urlsafe_b64decode(blob + '=' * (-len(blob) % 4))
                text = AESGCM(transfer_encryption_key()).decrypt(sealed[:12], sealed[12:], b'focus-clipboard-v1').decode('utf-8')
                print('relay_metadata', {'from_this_computer': message.get('deviceId') == config().get('deviceId'),
                      'characters': len(text), 'matches_windows': text == value})
        except Exception as error:
            print('relay_error_type', type(error).__name__)
        if args.android:
            def read_preferences(name):
                data = subprocess.check_output(['adb', '-s', args.android, 'exec-out', 'run-as',
                    'co.heyin.focusime', 'cat', 'shared_prefs/' + name + '.xml'], stderr=subprocess.DEVNULL)
                return ET.fromstring(data)
            try:
                history = read_preferences('ime_clipboard')
                latest = next((json.loads(node.text or '[]')[:1] for node in history
                               if node.tag == 'string' and node.get('name') == 'items'), [])
                print('android_recent_hint', {'present': bool(latest),
                      'matches_windows': bool(latest and latest[0] == value)})
            except Exception as error:
                print('android_hint_error_type', type(error).__name__)
            allowed = {'startedAt', 'captureCallbackAt', 'captureStatus', 'capturedBytes', 'capturedAt',
                       'lastErrorType', 'lastErrorAt', 'lastHttpStatus', 'lastLanPeers', 'lastLanDelivered',
                       'publishedAt', 'publishRoute', 'appliedAt'}
            try:
                state = read_preferences('ime_clipboard_sync_state')
                print('android_sync', {node.get('name'): node.text if node.tag == 'string' else node.get('value')
                                      for node in state if node.get('name') in allowed})
            except Exception as error:
                print('android_state_error_type', type(error).__name__)
    finally:
        window.destroy()


if __name__ == '__main__':
    main()
