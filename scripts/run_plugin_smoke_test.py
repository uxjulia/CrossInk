#!/usr/bin/env python3
"""Exercise SD plugins against isolated HTTP/TLS fixtures and a simulator build."""
import argparse
import gzip
import base64
import hashlib
import zipfile
import zlib
import http.server
import json
import os
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--env', default='x4-pro-simulator')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--versions-only', action='store_true', help='Stop after checking picker versions and Hub badges')
    args = parser.parse_args()
    program = Path(os.environ.get("PLATFORMIO_BUILD_DIR", ROOT / ".pio/build")).resolve() / args.env / "program"
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='crossink-plugin-smoke-') as directory:
        work = Path(directory)
        sd = work / 'fs_'
        def write(path, value):
            file = sd / path.lstrip('/')
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(json.dumps(value) if isinstance(value, (dict, list)) else value)
        # Real AES fixtures: raw-deflate ADEPT and stored LCP resources.
        for bits in (128, 256):
            plain = b'<html><body>Protected fixture text</body></html>'
            if bits == 128:
                compressor = zlib.compressobj(wbits=-15)
                payload = compressor.compress(plain) + compressor.flush()
            else:
                payload = plain
            key = bytes(range(bits // 8)); iv = bytes(range(16))
            cipher = subprocess.run(['openssl', 'enc', f'-aes-{bits}-cbc', '-K', key.hex(), '-iv', iv.hex()],
                                    input=payload, capture_output=True, check=True).stdout
            book = sd / f'Books/protected{bits}.epub'; book.parent.mkdir(parents=True, exist_ok=True)
            manifest = f'<encryption><EncryptedData><EncryptionMethod Algorithm="http://www.w3.org/2001/04/xmlenc#aes{bits}-cbc"/><CipherData><CipherReference URI="chapter.xhtml"/></CipherData><EncryptionProperties><Compression Method="{8 if bits == 128 else 0}" OriginalLength="{len(plain)}"/></EncryptionProperties></EncryptedData></encryption>'
            if bits == 128:
                manifest = manifest.replace(f' OriginalLength="{len(plain)}"', '')
                manifest = manifest.replace('Algorithm=', 'Algorithm = ').replace('URI=', 'URI = ')
            with zipfile.ZipFile(book, 'w') as archive:
                archive.writestr('mimetype', 'application/epub+zip')
                archive.writestr('META-INF/container.xml', '<container><rootfiles><rootfile full-path="content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
                archive.writestr('content.opf', '<package version="2.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">protected-fixture</dc:identifier><dc:title>Protected fixture</dc:title><dc:creator>Test author</dc:creator><dc:language>en</dc:language></metadata><manifest><item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="chapter"/></spine></package>')
                archive.writestr('META-INF/encryption.xml', manifest)
                archive.writestr('chapter.xhtml', iv + cipher)
                archive.writestr('plain.txt', 'plain resource')
        tilt_preferences = {'tiltPageTurn': 1, 'tiltPageTurnDirection': 2, 'tiltNextPageOnly': 1, 'tiltSensitivity': 2}
        if args.env == 'simulator':
            write('/.crosspoint/crossink-settings.json', tilt_preferences)
        event_attempts = []
        encoded_downloads = set()
        forbidden_requests = []
        catalog_requests = set()
        one_shot_fetches = []
        class Fixture(http.server.BaseHTTPRequestHandler):
            protocol_version = 'HTTP/1.1'
            def log_message(self, *args):
                pass
            def do_POST(self):
                body = self.rfile.read(int(self.headers.get('Content-Length', 0)))
                if self.path.startswith('/fetch-one-shot/'):
                    one_shot_fetches.append((self.path, body, self.headers.get('Range')))
                    if self.path.endswith('/redirect'):
                        self.send_response(307)
                        self.send_header('Location', '/fetch-one-shot/replayed')
                        self.send_header('Content-Length', '0')
                        self.end_headers()
                    else:
                        error = self.path.endswith('/error')
                        payload = ('x' * 511 + 'é trailing').encode() if error else body
                        self.send_response(403 if error else 200)
                        self.send_header('Content-Length', str(len(payload)))
                        self.end_headers()
                        self.wfile.write(payload)
                    return
                if self.path.startswith('/forbidden'):
                    forbidden_requests.append(self.path)
                if self.path == '/events':
                    event_attempts.append(body)
                    self.send_response(503 if len(event_attempts) == 1 else 200)
                    self.send_header('Content-Length', '0')
                    self.end_headers()
                    return
                if self.path == '/auth':
                    value = {'user_code': 'TEST-123', 'verification_uri': 'https://example.invalid/activate',
                             'device_code': 'fixture-code', 'interval': 3, 'expires_in': 60}
                else:
                    assert b'fixture-code' in body
                    value = {'access_token': 'signed-in'}
                payload = json.dumps(value).encode()
                self.send_response(200)
                self.send_header('Content-Length', str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)
            def do_GET(self):
                url = f'https://localhost:{self.server.server_port}'
                if self.path.startswith('/forbidden'):
                    forbidden_requests.append(self.path)
                if self.path == '/signed':
                    assert self.headers.get('Authorization') == 'Bearer signed-in'
                    data = json.dumps([{'title': 'Signed-in library', 'url': url + '/book'}]).encode()
                elif urllib.parse.urlsplit(self.path).path == '/json':
                    catalog_requests.add(self.path)
                    # A filtered row shares the title, but has a different ID/version.
                    # Its large details must neither match nor exhaust a retained-row budget.
                    rows = [{'title': 'Fixture', 'id': 'wrong', 'version': '0',
                             'requires': 'catalog.missing', 'description': 'wrong' * 380,
                             'author': 'a' * 1900, 'repository': 'r' * 1900,
                             'details': {'url': url + '/wrong-details', 'format': 'html'}}]
                    rows += [{'title': title, 'id': str(i), 'version': '1', 'url': url + '/book/Café stories',
                              'description': 'selected' + 'x' * 1890, 'author': 'a' * 1900,
                              'repository': 'r' * 1900,
                              'details': {'url': '/details', 'format': 'html'}}
                             for i, title in enumerate(['Fixture', 'Second book', 'Café stories'])]
                    data = json.dumps(rows).encode()
                elif self.path == '/details':
                    catalog_requests.add(self.path)
                    data = ('<h1>Fixture details</h1><p>Café &amp; catalog</p>' + '<p>Long description for paging.</p>' * 60).encode()
                elif self.path == '/lists':
                    catalog_requests.add(self.path)
                    data = json.dumps({'catalog': {'sections': [
                        {'label': 'Filtered section', 'view': {'href': '/forbidden-list'}, 'needs': ['not-supported']},
                        {'label': 'Books', 'view': {'href': '/json?section={list_id_enc}', 'id': 'Fiction & essays'},
                         'needs': ['catalog.list_index_mapping', 'catalog.server_paths']},
                    ]}}).encode()
                elif self.path == '/xml':
                    data = ('<files>' + ''.join(f'<file url="{url}/book/{i}" title="Book {i:03}"/>'
                                                for i in range(200)) + '</files>').encode()
                elif self.path == '/bundles':
                    data = json.dumps([{'id': 'installed', 'title': 'Example plugin',
                                        'base': url + '/bundle/Café scripts', 'files': ['plugin.js']}]).encode()
                elif self.path == '/missing':
                    self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers(); return
                elif self.path in ('/book/Caf%C3%A9%20stories', '/bundle/Caf%C3%A9%20scripts/plugin.js'):
                    encoded_downloads.add(self.path)
                    data = b'fixture book contents\n'
                elif self.path in ('/ignore-range', '/ignore-range-empty'):
                    data = (b'' if self.path == '/ignore-range-empty' and self.headers.get('Range')
                            else b'full body from byte zero\n' if self.headers.get('Range')
                            else b'old staged prefix differs\n')
                elif self.path == '/echo':
                    data = json.dumps({'authorization': self.headers.get('Authorization')}).encode()
                else:
                    data = b'fixture book contents\n'
                status = 200
                total = len(data)
                if self.headers.get('Range') and self.path not in ('/ignore-range', '/ignore-range-empty'):
                    offset = int(self.headers['Range'].split('=')[1].split('-')[0])
                    data = data[offset:]
                    status = 206
                    self.send_response(status)
                    self.send_header('Content-Range', f'bytes {offset}-{total - 1}/{total}')
                else:
                    self.send_response(status)
                self.send_header('Content-Length', str(len(data)))
                self.send_header('Content-Type', 'application/octet-stream')
                self.send_header('ETag', '"fixture-v1"')
                self.end_headers()
                self.wfile.write(data)
        fixture = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture)
        cert, key = work / 'cert.pem', work / 'key.pem'
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1',
                        '-subj', '/CN=localhost', '-keyout', str(key), '-out', str(cert)],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        fixture.socket = context.wrap_socket(fixture.socket, server_side=True)
        threading.Thread(target=fixture.serve_forever, daemon=True).start()
        origin = f'https://localhost:{fixture.server_port}'
        subscriptions = {}
        for name in ('reader.open', 'reader.exit', 'reader.session', 'book.downloaded', 'sleep.enter'):
            body = ('book.downloaded:{event.id}:{event.path}:{event.plugin}' if name == 'book.downloaded'
                    else '{event.id}:{event.book}:{event.ts}')
            subscriptions[name] = {'connect': name == 'reader.exit', 'request': {'url': origin + '/events', 'body': body}}
        write('/plugins/events/device.json', {'title': 'Event fixture', 'version': 'V2.3.4', 'events': subscriptions})
        write('/plugins/json/manifest.json', {'version': '1.2.3'})
        write('/plugins/json/device.json', {'title': 'Library catalog', 'version': '9.9.9', 'browse': {'url': origin + '/json',
              'fields': {'title': 'title', 'id': 'id', 'version': 'version', 'url': 'url',
                         'description': 'description', 'detail_author': 'author', 'repository': 'repository',
                         'details_url': 'details.url', 'details_format': 'details.format'}, 'lists_url': origin + '/lists',
              'lists_items': 'catalog.sections', 'lists_fields': {'title': 'label', 'url': 'view.href',
                  'id': 'view.id', 'requires': 'needs'},
              'compatibility': {'requires': 'requires'}},
              'download': {'url': '{url}', 'filename': '{title}.txt', 'dest_dir': '/Books'}})
        write('/plugins/auth/manifest.json', {'version': 'invalid'})
        write('/plugins/auth/device.json', {'title': 'Sign-in catalog', 'version': '4.5.6',
              'token': {'file': 'token.json', 'path': 'access_token'},
              'browse': {'url': origin + '/signed', 'headers': {'Authorization': 'Bearer {token}'},
                         'fields': {'title': 'title', 'url': 'url'}},
              'download': {'url': '{url}'},
              'auth': {'type': 'device_code', 'request': {'url': origin + '/auth'},
                       'poll': {'url': origin + '/token', 'body': '{"code":"{device_code}"}'}}})
        write('/plugins/json/plugin.js', 'CrossPoint.registerPlugin((container) => { container.textContent = "Fixture plugin"; });')
        write('/plugins/xml/device.json', {'title': 'XML directory', 'browse': {'url': origin + '/xml',
              'format': 'xml', 'item': 'file', 'fields': {'title': '@title', 'url': '@url'}}, 'download': {}})
        write('/plugins/bundles/device.json', {'title': 'Plugin catalog', 'browse': {'url': origin + '/bundles',
              'fields': {'title': 'title', 'id': 'id'}}, 'download': {'dest_dir': '/.crosspoint/plugins',
              'bundle': {'base': 'base', 'files': 'files', 'subdir': '{id}'}}})
        write('/plugins/installed/manifest.json', {'title': 'Browser tools', 'version': '3.4.5'})
        write('/plugins/installed/plugin.js', 'old')
        write('/plugins/installed/.config.json', {'keep': True})
        write('/plugins/installed/.secrets/value', 'preserve')
        content_plugin_dir = '/.crosspoint/plugins/protected-content'
        write(content_plugin_dir + '/plugin.js', 'CrossPoint.registerPlugin(() => {});')
        write(content_plugin_dir + '/other.json', {'unrelated': True})
        write('/.crosspoint/content.key', 'legacy fixture')
        write('/.hidden/content.key', 'unrelated fixture')
        write('/.crosspoint/wifi.json', {'private': True})
        with socket.socket() as port_probe:
            port_probe.bind(('127.0.0.1', 0)); port = port_probe.getsockname()[1]
        env = os.environ | {'SDL_VIDEODRIVER': 'dummy', 'CROSSINK_SIMULATOR_SMOKE_TEST': '1',
            'CROSSINK_SIMULATOR_SMOKE_PLUGINS': '1', 'CROSSINK_PLUGIN_CAPTURES': str(args.output.resolve()),
            'CROSSPOINT_SIM_HTTP_PORT': str(port)}
        if args.versions_only:
            env['CROSSINK_PLUGIN_VERSIONS_ONLY'] = '1'
        log = args.output / 'plugin-smoke.log'
        with log.open('w') as output:
            process = subprocess.Popen([str(program)], cwd=work, env=env,
                                       stdout=output, stderr=subprocess.STDOUT)
            base = f'http://127.0.0.1:{port}'
            def request(path, body=None, expected=200, headers=None):
                data = json.dumps(body).encode() if isinstance(body, dict) else body
                hdr = {'Content-Type': 'application/json'} if isinstance(body, dict) else {}
                hdr.update(headers or {})
                req = urllib.request.Request(base + path, data=data, headers=hdr)
                try:
                    response = urllib.request.urlopen(req, timeout=20)
                except urllib.error.HTTPError as error:
                    response = error
                assert response.status == expected, (path, response.status, response.read())
                result = response.read()
                if response.headers.get('Content-Encoding') == 'gzip': result = gzip.decompress(result)
                return result, response.headers
            try:
                if args.versions_only:
                    assert process.wait(timeout=90) == 0, log.read_text()[-5000:]
                    assert 'Installed version picker and Hub badge assertions passed' in log.read_text()
                    print(f'Plugin version smoke passed. Screenshot and log: {args.output.resolve()}')
                    return
                deadline = time.monotonic() + 90
                while True:
                    if process.poll() is not None: raise RuntimeError(log.read_text()[-5000:])
                    try:
                        plugins, _ = request('/api/plugins')
                        break
                    except (urllib.error.URLError, ConnectionError):
                        if time.monotonic() >= deadline: raise TimeoutError(log.read_text()[-5000:])
                        time.sleep(.1)
                if args.env == 'simulator':
                    settings_body, _ = request('/api/settings')
                    settings = {row['key']: row for row in json.loads(settings_body)}
                    assert not tilt_preferences.keys() & settings.keys(), settings.keys()
                    for key in ('shortPwrBtn', 'longPwrBtn', 'longPressMenuAction', 'longPressBackAction'):
                        assert not any('tilt' in option.lower() for option in settings[key]['options'])
                    last_action = len(settings['shortPwrBtn']['options']) - 1
                    request('/api/settings', {'shortPwrBtn': last_action} | dict.fromkeys(tilt_preferences, 0))
                    settings_body, _ = request('/api/settings')
                    settings = {row['key']: row for row in json.loads(settings_body)}
                    assert settings['shortPwrBtn']['value'] == last_action
                    saved = json.loads((sd / '.crosspoint/crossink-settings.json').read_text())
                    assert all(saved[key] == value for key, value in tilt_preferences.items()), saved
                elif args.env == 'simulator-X3':
                    settings_body, _ = request('/api/settings')
                    settings = {row['key']: row for row in json.loads(settings_body)}
                    assert settings['tiltSensitivity']['options'] == ['Low', 'Normal', 'High']
                    assert settings['tiltSensitivity']['value'] == 1
                    for value in (0, 1, 2):
                        request('/api/settings', {'tiltSensitivity': value})
                        settings_body, _ = request('/api/settings')
                        settings = {row['key']: row for row in json.loads(settings_body)}
                        assert settings['tiltSensitivity']['value'] == value
                        saved = json.loads((sd / '.crosspoint/crossink-settings.json').read_text())
                        assert saved['tiltSensitivity'] == value
                    request('/api/settings', {'tiltSensitivity': 255})
                    settings_body, _ = request('/api/settings')
                    settings = {row['key']: row for row in json.loads(settings_body)}
                    assert settings['tiltSensitivity']['value'] == 2
                assert len(event_attempts) >= 6 and event_attempts[0] == event_attempts[1], event_attempts
                installed = {plugin['name']: plugin for plugin in json.loads(plugins)}
                assert installed['json']['hasPluginJs'] is True
                assert installed['json']['title'] == 'Library catalog'
                assert installed['events']['hasPluginJs'] is False
                assert installed['events']['title'] == 'Event fixture'
                script, script_headers = request('/plugin?name=json&file=plugin.js')
                assert b'registerPlugin' in script
                etag = script_headers['ETag']
                assert etag == '"' + hashlib.md5(script).hexdigest() + '"'
                assert script_headers['Cache-Control'] == 'no-cache'
                unchanged, cached_headers = request('/plugin?name=json&file=plugin.js', expected=304,
                                                    headers={'If-None-Match': etag})
                assert unchanged == b'' and cached_headers['ETag'] == etag
                # Same-size edits must invalidate the validator even without a clock.
                updated = script.replace(b'registerPlugin', b'registerPlugiN', 1)
                write('/plugins/json/plugin.js', updated.decode())
                changed, changed_headers = request('/plugin?name=json&file=plugin.js',
                                                   headers={'If-None-Match': etag})
                assert changed == updated and changed_headers['ETag'] != etag
                write('/plugins/json/plugin.js', script.decode())
                host, host_headers = request('/js/plugin-host.js')
                legacy_host, legacy_headers = request('/plugin-host.js')
                assert b'registerPlugin' in host and host == legacy_host
                assert host_headers['Content-Type'] == legacy_headers['Content-Type'] == 'application/javascript'
                for page in ('/plugins-run', '/plugins', '/settings', '/files'):
                    markup, _ = request(page)
                    assert b'src="/js/plugin-host.js"' in markup, page
                relay, headers = request('/api/relay', {'plugin': 'json', 'url': origin + '/echo',
                                         'headers': {'Authorization': 'Bearer fixture'}})
                assert headers['X-Relay-Status'] == '200'
                assert json.loads(relay)['authorization'] == 'Bearer fixture'
                result, _ = request('/api/crypto', {'op': 'sha256', 'data': base64.b64encode(b'fixture').decode()})
                assert base64.b64decode(json.loads(result)['data']) == hashlib.sha256(b'fixture').digest()
                a, _ = request('/api/status?plugin=json'); b, _ = request('/api/status?plugin=other')
                assert len(json.loads(a)['deviceId']) == 64 and json.loads(a)['deviceId'] != json.loads(b)['deviceId']
                request('/api/book-key', {}, expected=400)
                request('/api/book-key', {'path': '/Books/protected256.epub', 'key': base64.b64encode(bytes(range(32))).decode(), 'expires': 0})
                assert len((sd / 'Books/protected256.epub.key').read_bytes()) == 74

                request('/api/fetch', {'url': origin + '/book', 'dest': '/.crosspoint/wifi.json'}, expected=400)
                # Upstream #4202: a body-bearing request streams exactly once
                # without Range or a redirect replay, preserving binary bytes.
                oneshot = {'method': 'post', 'body': 'fixture\0request', 'dest': '/Books/one-shot.txt'}
                result, _ = request('/api/fetch', oneshot | {'url': origin + '/fetch-one-shot/ok'})
                assert json.loads(result)['complete'] and (sd / 'Books/one-shot.txt').read_bytes() == b'fixture\0request'
                result, _ = request('/api/fetch', oneshot | {'url': origin + '/fetch-one-shot/redirect'})
                assert json.loads(result)['status'] == 307 and not json.loads(result)['complete']
                result, _ = request('/api/fetch', oneshot | {'url': origin + '/fetch-one-shot/error'})
                assert json.loads(result)['status'] == 403 and json.loads(result)['body'] == 'x' * 511
                assert (sd / 'Books/one-shot.txt').read_bytes() == b'fixture\0request'
                for invalid in ({'offset': 1}, {'maxBytes': 1}, {'body': 'b' * 4097}, {'body': []},
                                {'method': False}, {'method': 'HEAD'}, {'method': 'POST\0GET'}):
                    request('/api/fetch', oneshot | {'url': origin + '/fetch-one-shot/invalid'} | invalid,
                            expected=400)
                assert one_shot_fetches == [(f'/fetch-one-shot/{action}', b'fixture\0request', None)
                                            for action in ('ok', 'redirect', 'error')]
                request('/download?path=/.crosspoint/wifi.json', expected=403)
                # Match the plugin's two-step read with Show Hidden Files off.
                body, _ = request('/api/files?path=/')
                assert '.crosspoint' not in {row['name'] for row in json.loads(body)}
                body, _ = request(f'/api/files?path={content_plugin_dir}')
                assert json.loads(body) == []
                body, _ = request('/api/files?path=/.crosspoint')
                assert {row['name'] for row in json.loads(body)} == {'content.key'}
                body, _ = request('/download?path=/.crosspoint/content.key')
                assert body == b'legacy fixture'
                for name in ('content.key', 'activation.json'):
                    write(f'{content_plugin_dir}/{name}', 'current fixture')
                    body, _ = request(f'/download?path={content_plugin_dir}/{name}')
                    assert body == b'current fixture'
                body, _ = request(f'/api/files?path={content_plugin_dir}')
                assert {row['name'] for row in json.loads(body)} == {'content.key', 'activation.json'}
                request(f'/download?path={content_plugin_dir}/other.json', expected=403)
                request('/api/files?path=/.hidden', expected=403)
                request('/download?path=/.hidden/content.key', expected=403)
                write(content_plugin_dir + '/.installing', '')
                request('/download?path=/.crosspoint/content.key', expected=403)
                (sd / (content_plugin_dir + '/.installing').lstrip('/')).unlink()
                write('/Books/browser.txt', 'old book')
                offset = 0
                for _ in range(20):
                    result, _ = request('/api/fetch', {'url': origin + '/book', 'dest': '/Books/browser.txt',
                                                      'plugin': 'json', 'maxBytes': 5, 'offset': offset})
                    result = json.loads(result)
                    assert not result.get('error'), result
                    if result['complete']: break
                    assert (sd / 'Books/browser.txt').read_text() == 'old book'
                    offset = result['bytes']
                else: raise AssertionError('fetch never completed')
                assert (sd / 'Books/browser.txt').read_bytes() == b'fixture book contents\n'
                result, _ = request('/api/fetch', {'url': origin + '/book', 'dest': '/Books/unnamed.txt'})
                assert json.loads(result)['complete']
                expected_sources = {'/Books/browser.txt': 'json', '/Books/unnamed.txt': ''}
                outbox = sd / 'plugins/events/events.jsonl'
                try:
                    queued = outbox.read_text().splitlines()
                except FileNotFoundError:
                    queued = []
                fetch_sources = {}
                for line in queued:
                    event = json.loads(line)
                    values = event['vars']
                    if event['e'] == 'book.downloaded' and values.get('path') in expected_sources:
                        fetch_sources[event['id']] = (values['path'], values['plugin'])
                # The simulator may deliver an event between requests. Include any already received.
                for body in event_attempts:
                    if body.startswith(b'book.downloaded:'):
                        _, event_id, path, plugin = body.decode().split(':', 3)
                        if path in expected_sources:
                            fetch_sources[event_id] = (path, plugin)
                assert sorted(fetch_sources.values()) == sorted(expected_sources.items()), fetch_sources
                result, _ = request('/api/fetch', {'url': origin + '/missing', 'dest': '/Books/browser.txt'})
                assert json.loads(result).get('error') or not json.loads(result)['complete']
                assert (sd / 'Books/browser.txt').read_bytes() == b'fixture book contents\n'
                for endpoint, succeeds in [('ignore-range', True), ('ignore-range-empty', False)]:
                    dest = '/Books/range-fallback.txt'
                    published = sd / dest.lstrip('/')
                    write(dest, 'original installed book')
                    fetch_args = {'url': f'{origin}/{endpoint}', 'dest': dest, 'maxBytes': 5}
                    body, _ = request('/api/fetch', fetch_args)
                    first = json.loads(body)
                    assert not first['complete'] and first['bytes'] == 5, first
                    assert published.read_bytes() == b'original installed book'
                    fetch_args['offset'] = first['bytes']
                    body, _ = request('/api/fetch', fetch_args, expected=200 if succeeds else 502)
                    result = json.loads(body)
                    assert result['complete'] == succeeds, result
                    assert published.read_bytes() == (b'full body from byte zero\n' if succeeds
                                                      else b'original installed book')
                    if succeeds:
                        assert result['status'] == 200 and result['bytes'] == len(published.read_bytes()), result
                boundary = 'plugin-test-boundary'
                multipart = (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="file"\r\n'
                             'Content-Type: application/octet-stream\r\n\r\nupdated\r\n'
                             f'--{boundary}--\r\n').encode()
                request('/api/plugin-fs?plugin=json&path=/plugins/json/config.json', multipart,
                        headers={'Content-Type': f'multipart/form-data; boundary={boundary}'})
                assert (sd / 'plugins/json/config.json').read_text() == 'updated'
                submitted, _ = request('/api/plugin-jobs', {'plugin': 'json', 'action': 'refresh', 'args': {'a': 1}})
                job = json.loads(submitted)['id']
                claimed, _ = request('/api/plugin-jobs/claim?plugin=json'); claim = json.loads(claimed)['claim']
                request('/api/plugin-jobs/complete', {'id': job, 'claim': claim + 1, 'ok': True}, expected=409)
                request('/api/plugin-jobs/complete', {'id': job, 'claim': claim, 'ok': True, 'result': {'done': True}})
                status, _ = request(f'/api/plugin-jobs/status?id={job}'); assert json.loads(status)['state'] == 'done'
                write('/plugin-web-done', 'done')
                assert process.wait(timeout=10) == 0
                assert not forbidden_requests, forbidden_requests
                assert {'/lists', '/json?section=Fiction%20%26%20essays', '/details'} <= catalog_requests, catalog_requests
                assert encoded_downloads == {
                    "/book/Caf%C3%A9%20stories", "/bundle/Caf%C3%A9%20scripts/plugin.js"
                }, encoded_downloads
                other_env = env | {'CROSSINK_VERIFY_COPIED_KEYS': '1',
                                   'CROSSINK_DEVICE_SECRET_PATH': str(work / 'second-device-secret')}
                copied = subprocess.run([str(program)], cwd=work,
                                        env=other_env, stdout=output, stderr=subprocess.STDOUT, timeout=30)
                assert copied.returncode == 0, 'Copied key accepted or second-device test failed'

            finally:
                if process.poll() is None: process.kill(); process.wait()
                fixture.shutdown()
        print('Plugin smoke passed: catalogs, touch, HTTPS, repeated bundles, sign-in, tokens, relay, staged fetch, uploads, jobs, protected paths, AES-128/AES-256, wrapped keys, expiry, tamper and second-device rejection.')
        print(f'Screenshots and log: {args.output.resolve()}')


if __name__ == '__main__':
    main()
