#!/usr/bin/env python3

from flask import Flask, request, redirect, send_file, Response, jsonify
from influxdb import InfluxDBClient
import atexit
import threading
import queue
import configparser
import logging
import uuid
import os
import json
import io
import re
import sqlite3
from contextlib import closing


def extract_description(lua_content):
    """Extract the return value of the description() function from lua content."""
    if isinstance(lua_content, bytes):
        lua_content = lua_content.decode('utf-8', errors='replace')
    match = re.search(
        r"function\s+description\s*\(\s*\)\s*\n\s*return\s+['\"](.+?)['\"]\s*\n",
        lua_content,
    )
    if match:
        return match.group(1)
    return ''


def extract_luadoc(lua_content, directive):
    """Extract a @directive value from LuaDoc comments."""
    if isinstance(lua_content, bytes):
        lua_content = lua_content.decode('utf-8', errors='replace')
    match = re.search(r'--\s*@' + re.escape(directive) + r'\s+(.+)', lua_content)
    if match:
        return match.group(1).strip()
    return ''


def derive_name(filename):
    """Derive a human-readable name from the lua filename stem."""
    stem = os.path.splitext(os.path.basename(filename))[0]
    parts = stem.split('_')
    if len(parts) > 1 and parts[0] in ('tree', 'brush'):
        parts = parts[1:]
    words = []
    for part in parts:
        sub = re.sub(r'([a-z])([A-Z])', r'\1 \2', part)
        words.extend(sub.split())
    return ' '.join(w.capitalize() for w in words)


def scan_scripts(config):
    base_dir = config.get('scripts', 'directory', fallback='scripts')
    catalog = {}
    for script_type, subdir in [('generator', 'script'), ('brush', 'brush'), ('selectionmode', 'selectionmode')]:
        dir_path = os.path.join(base_dir, subdir)
        if not os.path.isdir(dir_path):
            logging.warning("Script directory not found: %s", dir_path)
            continue
        for filename in os.listdir(dir_path):
            if not filename.endswith('.lua'):
                continue
            lua_path = os.path.join(dir_path, filename)
            json_path = os.path.join(dir_path, filename[:-4] + '.json')
            meta = {}
            if os.path.isfile(json_path):
                with open(json_path, 'r') as f:
                    meta = json.load(f)
            with open(lua_path, 'rb') as f:
                content = f.read()
            name = filename[:-4]
            if meta:
                display_name = meta.get('name', name)
                description = meta.get('description', '')
                version = meta.get('version', '')
                author = meta.get('author', '')
            else:
                display_name = derive_name(filename)
                description = extract_description(content)
                version = extract_luadoc(content, 'version') or '1.0.0'
                author = extract_luadoc(content, 'author') or 'vengi'
            catalog[filename] = {
                'type': script_type,
                'name': display_name,
                'description': description,
                'version': version,
                'author': author,
                'filename': filename,
                'content': content,
            }
    return catalog


def worker(db, q):
    while True:
        item = q.get()
        metric_name = item[0]
        value = item[1]
        uuid = item[2]
        tags = item[3]
        metric_json = [
            {
                "measurement": metric_name,
                "tags": tags,
                "fields": {
                    "value": value,
                    "uuid": uuid
                }
            }
        ]
        try:
            db.write_points(metric_json)
        except Exception as error:
            # A bad point or a failed request must not stop the only consumer.
            logging.error("InfluxDB write failed (%s), dropping one metric", type(error).__name__)
        finally:
            q.task_done()


def create_app(config=None):
    app = Flask(__name__)
    q = queue.Queue(maxsize=1024)

    @app.after_request
    def public_read_cors(response):
        # The web editor can run on another host or a local development port.
        if request.endpoint == 'highscore':
            response.headers['Access-Control-Allow-Origin'] = '*'
            response.headers['Cache-Control'] = 'no-store'
            if request.method == 'OPTIONS':
                response.headers['Access-Control-Allow-Methods'] = 'GET, POST, OPTIONS'
                response.headers['Access-Control-Allow-Headers'] = 'Content-Type'
        elif request.endpoint in ('browserData', 'scripts', 'scripts_download'):
            response.headers['Access-Control-Allow-Origin'] = '*'
            if request.method == 'OPTIONS':
                response.headers['Access-Control-Allow-Methods'] = 'GET, HEAD, OPTIONS'
        return response

    if config is None:
        config = configparser.ConfigParser()
        config.read('config.ini')

        logging.basicConfig(level=logging.INFO)
        host = config.get('influx', 'host')
        port = int(config.get('influx', 'port'))
        database = config.get('influx', 'database')
        username = config.get('influx', 'username')
        password = config.get('influx', 'password')
        db = InfluxDBClient(host, port, username, password, database, timeout=5, retries=3)
        def shutdown():
            db.close()
        atexit.register(shutdown)
        threading.Thread(target=worker, name='vengi-api-worker', daemon=True, args=(db, q)).start()

    script_catalog = scan_scripts(config)
    logging.info("Loaded %d lua scripts into memory", len(script_catalog))

    reload_interval = config.getint('scripts', 'reload_interval', fallback=300)

    def reload_scripts():
        nonlocal script_catalog
        script_catalog = scan_scripts(config)
        logging.info("Reloaded %d lua scripts into memory", len(script_catalog))
        if reload_interval > 0:
            t = threading.Timer(reload_interval, reload_scripts)
            t.daemon = True
            t.start()

    if reload_interval > 0:
        t = threading.Timer(reload_interval, reload_scripts)
        t.daemon = True
        t.start()
        logging.info("Script reload scheduled every %d seconds", reload_interval)

    def insertMetric(metric_name, value, uuid, tags):
        try:
            q.put_nowait((metric_name, value, uuid, tags))
        except queue.Full:
            logging.warning("InfluxDB queue full, dropping one metric")
            return False
        return True

    @app.route('/')
    def home():
        return redirect("http://vengi-voxel.github.io/vengi/", code=302)

    @app.route('/browser-data')
    def browserData():
        return send_file("voxbrowser-sources.json", as_attachment=True, download_name="voxbrowser-sources.json")

    @app.route('/crashlog', methods = ['POST'])
    def crashlog():
        body = request.get_data()
        if not body:
            return Response("Missing crashlog data", status=400)
        fileuuid = uuid.uuid4()
        fileuuidstr = str(fileuuid)

        userAgent = request.headers.get('User-Agent', 'Unknown')
        operatingSystem = request.headers.get('X-OperatingSystem', 'Unknown')
        operatingSystemVersion = request.headers.get('X-OperatingSystemVersion', '0.0')

        # Preserve the original bytes, including incomplete or non-UTF-8 log lines.
        with open(f"crashlogs/{fileuuidstr}.txt", "wb") as fo:
            fo.write(b"----------------------------\n")
            fo.write(f"Application: {userAgent}\n".encode("utf-8"))
            fo.write(f"OS: {operatingSystem}/{operatingSystemVersion}\n".encode("utf-8"))
            fo.write(body)

        tags = {}
        if '/' in userAgent:
            application, version = userAgent.split('/', 1)
        else:
            application = userAgent
            version = '0.0.0'
        tags['application'] = application
        tags['version'] = version
        tags['os'] = operatingSystem
        tags['osversion'] = operatingSystemVersion
        insertMetric("crashdump", "1", fileuuidstr, tags)

        return Response(status = 204)

    @app.route('/metric', methods = ['POST'])
    def metric():
        data = request.get_json(silent=True)
        if not isinstance(data, dict) or not isinstance(data.get('tags'), dict):
            return Response("Invalid metric or tags", status=400)
        for field in ('name', 'value', 'uuid'):
            if data.get(field) is None:
                return Response(f"Missing {field}", status=400)
        tags = data['tags']
        userAgent = request.headers.get('X-Vengi-User-Agent') or request.headers.get('User-Agent')
        if not userAgent:
            return Response("Missing User-Agent", status=400)

        if ' ' in userAgent:
            userAgent = userAgent[0 : userAgent.index(' ')]

        if '/' in userAgent:
            application, version = userAgent.split('/', 1)
        else:
            application = userAgent
            version = '0.0.0'
        tags['application'] = application
        tags['version'] = version

        if not insertMetric(data['name'], data['value'], data['uuid'], tags):
            return Response("Metric queue full", status=503)

        app.logger.debug('Got a metric - with {} in queue'.format(q.qsize()))
        return Response(status = 204)

    @app.route('/highscore', methods=['GET', 'POST'])
    def highscore():
        submit = request.method == 'POST'
        data = request.get_json(silent=True) if submit else request.args
        if not isinstance(data, dict):
            return Response("Expected JSON object", status=400)
        key = data.get('key')
        if not isinstance(key, str) or not re.fullmatch(r'[a-z0-9_]{1,32}', key):
            return Response("Invalid key", status=400)
        if submit:
            player, name, value = data.get('uuid'), data.get('name'), data.get('value')
            if not isinstance(player, str) or not re.fullmatch(
                    r'[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}', player):
                return Response("Invalid UUID", status=400)
            if not isinstance(name, str) or not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9 _.-]{0,15}', name.strip()):
                return Response("Invalid name", status=400)
            if type(value) is not int or not 1 <= value <= 2147483647:
                return Response("Invalid score", status=400)

        directory = os.environ.get('STATE_DIRECTORY', app.instance_path)
        os.makedirs(directory, exist_ok=True)
        with closing(sqlite3.connect(os.path.join(directory, 'highscores.db'))) as db, db:
            db.execute('''CREATE TABLE IF NOT EXISTS highscores (
                key TEXT NOT NULL, uuid TEXT NOT NULL, name TEXT NOT NULL, value INTEGER NOT NULL,
                PRIMARY KEY (key, uuid))''')
            db.execute('CREATE INDEX IF NOT EXISTS ranking ON highscores (key, value DESC, name)')
            if submit:
                db.execute('''INSERT INTO highscores (key, uuid, name, value) VALUES (?, ?, ?, ?)
                    ON CONFLICT (key, uuid) DO UPDATE SET name = excluded.name, value = excluded.value
                    WHERE excluded.value >= highscores.value''', (key, player.lower(), name.strip(), value))
            rows = db.execute('''SELECT DISTINCT name, value FROM highscores WHERE key = ?
                ORDER BY value DESC, name LIMIT 10''', (key,)).fetchall()
        return jsonify([{'name': name, 'value': value} for name, value in rows])

    @app.route('/scripts')
    def scripts():
        result = []
        for entry in script_catalog.values():
            result.append({
                'type': entry['type'],
                'name': entry['name'],
                'description': entry['description'],
                'version': entry['version'],
                'author': entry['author'],
                'filename': entry['filename'],
            })
        return jsonify(result)

    @app.route('/scripts/download/<filename>')
    def scripts_download(filename):
        entry = script_catalog.get(filename)
        if entry is None:
            return Response("Not found", status=404)
        insertMetric("script_download", "1", str(uuid.uuid4()), {
            'script_name': entry['name'],
            'script_type': entry['type'],
        })
        return send_file(
            io.BytesIO(entry['content']),
            as_attachment=True,
            download_name=filename,
            mimetype='application/x-lua',
        )

    return app

app = create_app()

if __name__ == "__main__":
    app.run(debug = True, port= 8000)
