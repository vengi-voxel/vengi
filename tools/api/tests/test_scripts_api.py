#!/usr/bin/env python3

import configparser
import json
import os
import queue
import sys
import tempfile
from unittest.mock import Mock

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from vengi import create_app, scan_scripts, worker


def _make_config(scripts_dir):
    config = configparser.ConfigParser()
    config.read_dict({'scripts': {'directory': scripts_dir}})
    return config


@pytest.fixture()
def script_dirs():
    with tempfile.TemporaryDirectory() as base:
        script_dir = os.path.join(base, 'script')
        brush_dir = os.path.join(base, 'brush')
        os.makedirs(script_dir)
        os.makedirs(brush_dir)

        # generator script with metadata
        with open(os.path.join(script_dir, 'noise.lua'), 'w') as f:
            f.write('-- noise generator\nfunction main() end\n')
        with open(os.path.join(script_dir, 'noise.json'), 'w') as f:
            json.dump({
                'name': 'Noise Generator',
                'description': 'Generates noise patterns',
                'version': '1.2.0',
                'author': 'TestAuthor',
            }, f)

        # generator script without metadata
        with open(os.path.join(script_dir, 'gradient.lua'), 'w') as f:
            f.write('-- gradient\nfunction main() end\n')

        # generator script with @author and @version LuaDoc directives but no json
        with open(os.path.join(script_dir, 'tree_oak.lua'), 'w') as f:
            f.write('-- @author OakAuthor\n-- @version 3.2.1\nfunction description()\n\treturn \'Creates an oak tree\'\nend\nfunction main() end\n')

        # brush script with metadata
        with open(os.path.join(brush_dir, 'path.lua'), 'w') as f:
            f.write('-- path brush\nfunction generate() end\n')
        with open(os.path.join(brush_dir, 'path.json'), 'w') as f:
            json.dump({
                'name': 'Path Brush',
                'description': 'Draws a path',
                'version': '0.1.0',
                'author': 'BrushAuthor',
            }, f)

        yield base


@pytest.fixture()
def client(script_dirs, tmp_path, monkeypatch):
    monkeypatch.setenv('STATE_DIRECTORY', str(tmp_path))
    app = create_app(config=_make_config(script_dirs))
    app.config['TESTING'] = True
    with app.test_client() as client:
        yield client


def test_highscore(client):
    def submit(player, name, value, key='example'):
        response = client.post('/highscore', json={
            'uuid': f'12345678-9abc-4def-8123-{player:012x}', 'key': key, 'name': name, 'value': value})
        assert response.status_code == 200
        return response.get_json()

    assert client.get('/highscore?key=example').get_json() == []
    assert submit(1, 'Sam', 42) == [{'name': 'Sam', 'value': 42}]
    assert submit(1, 'Other', 12) == [{'name': 'Sam', 'value': 42}]
    assert submit(1, 'Alex', 42) == [{'name': 'Alex', 'value': 42}]
    assert submit(1, 'Alex', 90) == [{'name': 'Alex', 'value': 90}]
    assert submit(14, 'Alex', 90) == [{'name': 'Alex', 'value': 90}]
    assert submit(1, 'Alex', 10, 'another') == [{'name': 'Alex', 'value': 10}]
    assert submit(2, 'Sam', 10, 'another') == [{'name': 'Alex', 'value': 10}, {'name': 'Sam', 'value': 10}]
    for i in range(2, 14):
        submit(i, 'Guest', i)
    response = client.get('/highscore?key=example')
    assert [row['value'] for row in response.get_json()] == [90, 13, 12, 11, 10, 9, 8, 7, 6, 5]
    assert response.headers['Access-Control-Allow-Origin'] == '*'
    assert 'POST' in client.options('/highscore').headers['Access-Control-Allow-Methods']


@pytest.mark.parametrize('bad', [
    {'key': ''}, {'key': '../example'}, {'uuid': 'unknown'}, {'name': '   '}, {'name': '<script>'},
    {'name': 'a' * 17}, {'value': True}, {'value': 1.5}, {'value': 0}, {'value': 2147483648},
])
def test_highscore_rejects_invalid_input(client, bad):
    data = {'uuid': '12345678-9abc-4def-8123-123456789012', 'name': 'Sam', 'key': 'example', 'value': 10}
    assert client.post('/highscore', json={**data, **bad}).status_code == 400
    assert client.get('/highscore?key=example').get_json() == []


@pytest.mark.parametrize("body", [
    b"valid \xc3\x96\r\n",
    b"\xa1\xbf\xd6broken\x00\n",
    b"cut off \xe2\x82",
])
def test_crashlog_preserves_bytes(client, tmp_path, monkeypatch, body):
    monkeypatch.chdir(tmp_path)
    logs = tmp_path / "crashlogs"
    logs.mkdir()
    resp = client.post('/crashlog', data=body, content_type='text/plain',
                       headers={'User-Agent': 'voxconvert/0.7.1.0/extra'})
    assert resp.status_code == 204
    log, = logs.glob('*.txt')
    assert log.read_bytes().split(b'\n', 3)[3] == body


def test_empty_crashlog(client):
    assert client.post('/crashlog', data=b'').status_code == 400


def test_worker_continues_after_write_failure(caplog):
    db = Mock()
    db.write_points.side_effect = [TimeoutError("private data"), True]
    q = Mock()
    q.get.side_effect = [('first', 1, 'a', {}), ('second', 0, 'b', {}), StopIteration]
    with pytest.raises(StopIteration):
        worker(db, q)
    assert q.task_done.call_count == 2
    assert db.write_points.call_args.args[0][0]['measurement'] == 'second'
    assert 'TimeoutError' in caplog.text
    assert 'private data' not in caplog.text


@pytest.mark.parametrize('headers, application, version', [
    ({'User-Agent': 'Mozilla/5.0 (Windows NT 10.0)', 'X-Vengi-User-Agent': 'vengi-scenegame/0.8.0.0'},
     'vengi-scenegame', '0.8.0.0'),
    ({'User-Agent': 'vengi-voxconvert/0.7.1.0'}, 'vengi-voxconvert', '0.7.1.0'),
])
def test_metric_application(script_dirs, monkeypatch, headers, application, version):
    pending = queue.Queue()
    monkeypatch.setattr(queue, 'Queue', lambda maxsize: pending)
    app = create_app(_make_config(script_dirs))
    with app.test_client() as client:
        metric = {'name': 'start', 'value': 1, 'uuid': 'a', 'tags': {'os': 'Emscripten'}}
        assert client.post('/metric', json=metric, headers=headers).status_code == 204
        assert pending.get_nowait() == ('start', 1, 'a', {
            'os': 'Emscripten', 'application': application, 'version': version})


def test_metric_backpressure(script_dirs, tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    (tmp_path / 'crashlogs').mkdir()
    pending = queue.Queue(maxsize=1)
    monkeypatch.setattr(queue, 'Queue', lambda maxsize: pending)
    app = create_app(_make_config(script_dirs))
    with app.test_client() as client:
        metric = {'name': 'start', 'value': 0, 'uuid': 'a', 'tags': {}}
        assert client.post('/metric', json={}).status_code == 400
        assert client.post('/metric', json=metric).status_code == 204
        assert client.post('/metric', json=metric).status_code == 503
        assert client.post('/crashlog', data=b'\xff').status_code == 204
        assert client.get('/scripts/download/noise.lua').status_code == 200


class TestScriptsEndpoint:
    def test_returns_json_list(self, client):
        resp = client.get('/scripts')
        assert resp.status_code == 200
        assert resp.content_type == 'application/json'
        data = resp.get_json()
        assert isinstance(data, list)

    def test_contains_all_scripts(self, client):
        data = client.get('/scripts').get_json()
        filenames = {e['filename'] for e in data}
        assert filenames == {'noise.lua', 'gradient.lua', 'tree_oak.lua', 'path.lua'}

    def test_generator_type(self, client):
        data = client.get('/scripts').get_json()
        by_file = {e['filename']: e for e in data}
        assert by_file['noise.lua']['type'] == 'generator'
        assert by_file['gradient.lua']['type'] == 'generator'

    def test_brush_type(self, client):
        data = client.get('/scripts').get_json()
        by_file = {e['filename']: e for e in data}
        assert by_file['path.lua']['type'] == 'brush'

    def test_metadata_from_json(self, client):
        data = client.get('/scripts').get_json()
        by_file = {e['filename']: e for e in data}
        noise = by_file['noise.lua']
        assert noise['name'] == 'Noise Generator'
        assert noise['description'] == 'Generates noise patterns'
        assert noise['version'] == '1.2.0'
        assert noise['author'] == 'TestAuthor'

    def test_metadata_defaults_without_json(self, client):
        data = client.get('/scripts').get_json()
        by_file = {e['filename']: e for e in data}
        gradient = by_file['gradient.lua']
        assert gradient['name'] == 'Gradient'
        assert gradient['description'] == ''
        assert gradient['version'] == '1.0.0'
        assert gradient['author'] == 'vengi'

    def test_metadata_from_luadoc(self, client):
        data = client.get('/scripts').get_json()
        by_file = {e['filename']: e for e in data}
        oak = by_file['tree_oak.lua']
        assert oak['name'] == 'Oak'
        assert oak['description'] == 'Creates an oak tree'
        assert oak['version'] == '3.2.1'
        assert oak['author'] == 'OakAuthor'

    def test_no_content_field_exposed(self, client):
        data = client.get('/scripts').get_json()
        for entry in data:
            assert 'content' not in entry


class TestScriptsDownloadEndpoint:
    def test_download_valid_script(self, client):
        resp = client.get('/scripts/download/noise.lua')
        assert resp.status_code == 200
        assert b'noise generator' in resp.data
        assert resp.headers['Content-Type'].startswith('application/x-lua')

    def test_download_returns_attachment(self, client):
        resp = client.get('/scripts/download/path.lua')
        assert resp.status_code == 200
        disposition = resp.headers.get('Content-Disposition', '')
        assert 'attachment' in disposition
        assert 'path.lua' in disposition

    def test_download_unknown_file_returns_404(self, client):
        resp = client.get('/scripts/download/nonexistent.lua')
        assert resp.status_code == 404

    def test_download_path_traversal_returns_404(self, client):
        resp = client.get('/scripts/download/../../../etc/passwd')
        assert resp.status_code == 404

    def test_download_non_lua_returns_404(self, client):
        resp = client.get('/scripts/download/noise.json')
        assert resp.status_code == 404


class TestCors:
    @pytest.mark.parametrize('origin', [
        'http://localhost:8000',
        'http://localhost:8001',
        'https://vengi-voxel.github.io',
    ])
    @pytest.mark.parametrize('path,status', [
        ('/browser-data', 200),
        ('/scripts', 200),
        ('/scripts/download/noise.lua', 200),
        ('/scripts/download/missing.lua', 404),
    ])
    def test_public_reads_allow_browser_origins(self, client, origin, path, status):
        resp = client.get(path, headers={'Origin': origin})
        assert resp.status_code == status
        assert resp.headers.get('Access-Control-Allow-Origin') == '*'
        assert 'Access-Control-Allow-Credentials' not in resp.headers

    @pytest.mark.parametrize('path', ['/browser-data', '/scripts', '/scripts/download/noise.lua'])
    def test_public_read_preflight(self, client, path):
        resp = client.options(path, headers={
            'Origin': 'http://localhost:8000',
            'Access-Control-Request-Method': 'GET',
        })
        assert resp.status_code == 200
        assert resp.headers.get('Access-Control-Allow-Origin') == '*'
        methods = resp.headers.get('Access-Control-Allow-Methods', '').split(', ')
        assert 'GET' in methods
        assert 'POST' not in methods

    def test_cached_catalog_allows_browser_origin(self, client):
        first = client.get('/browser-data')
        resp = client.get('/browser-data', headers={
            'Origin': 'http://localhost:8000',
            'If-None-Match': first.headers['ETag'],
        })
        assert resp.status_code == 304
        assert resp.headers.get('Access-Control-Allow-Origin') == '*'

    @pytest.mark.parametrize('path', ['/metric', '/crashlog'])
    def test_write_endpoints_do_not_allow_cross_origin_posts(self, client, path):
        resp = client.options(path, headers={
            'Origin': 'http://localhost:8000',
            'Access-Control-Request-Method': 'POST',
            'Access-Control-Request-Headers': 'Content-Type',
        })
        assert 'Access-Control-Allow-Origin' not in resp.headers


class TestScanScripts:
    def test_empty_directory(self):
        with tempfile.TemporaryDirectory() as base:
            os.makedirs(os.path.join(base, 'script'))
            os.makedirs(os.path.join(base, 'brush'))
            catalog = scan_scripts(_make_config(base))
            assert catalog == {}

    def test_missing_directories(self):
        with tempfile.TemporaryDirectory() as base:
            catalog = scan_scripts(_make_config(base))
            assert catalog == {}

    def test_non_lua_files_ignored(self):
        with tempfile.TemporaryDirectory() as base:
            script_dir = os.path.join(base, 'script')
            os.makedirs(script_dir)
            with open(os.path.join(script_dir, 'readme.txt'), 'w') as f:
                f.write('not a lua script')
            catalog = scan_scripts(_make_config(base))
            assert catalog == {}

    def test_file_content_in_memory(self, script_dirs):
        catalog = scan_scripts(_make_config(script_dirs))
        assert b'noise generator' in catalog['noise.lua']['content']
        assert b'path brush' in catalog['path.lua']['content']
