"""Read-only smoke checks for a running local management window."""
import json
from urllib.request import Request, urlopen
from focus_sync import ROOT

address = json.loads((ROOT / 'management-window.json').read_text(encoding='utf-8'))
for route in ('', 'api/state', 'api/files', 'api/sync-state', 'api/mature-state'):
    url = address['url'] + (route if route else '?' + address['token'])
    request = Request(url, headers={'X-Page-Token': address['token']})
    with urlopen(request, timeout=5) as response:
        body = response.read()
        assert response.status == 200 and body
        if route:
            json.loads(body)
        else:
            assert '专注输入法'.encode('utf-8') in body
    print('PASS', route or 'management-page')
