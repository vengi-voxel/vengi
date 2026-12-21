# Vengi API

## Local development

Install Python 3, Flask and the InfluxDB Python client. On Debian, install
`python3-flask` and `python3-influxdb`. Use a local test database and keep
credentials out of version control.

Run `python3 vengi.py` from this directory. The development server enables
debugging and should only be used locally.

## Production

- Run the Flask application with a production WSGI server such as Gunicorn.
  Use a dedicated, unprivileged account and disable debug logging and automatic
  code reloading.
- Put a reverse proxy in front of the application. Restrict direct access to
  the application server and terminate HTTPS at the proxy.
- Keep code and configuration read-only for the service. Store crash reports
  outside the public web root, restrict access and define a retention policy.
  Treat uploaded logs as bytes. They may contain private data or invalid UTF-8.
- Monitor failed requests, dropped metrics, database availability and disk
  usage. A successful upload confirms storage of the report independently of
  the associated metric.

## Leaderboards

`GET /highscore?key=example` returns the ten highest scores for a key,
ordered by score descending and then by name. Only names and values are public.
Identical name and score pairs share one place, even across different devices.
`POST /highscore` accepts JSON and returns the updated list.

```json
{"uuid":"5d320fd0-5870-4531-9c30-328e0047182a","name":"Sam","key":"example","value":4200}
```

Use 1 to 32 lowercase ASCII letters, digits or underscores for the key.
Names start with a letter or digit and accept up to 16 ASCII letters,
digits, spaces, underscores, dots or hyphens. Scores are positive signed
32-bit integers. Each UUID keeps its best score per key. A tie can update
the name. Scores are self-reported and the UUID does not authenticate a user.

SQLite stores `highscores.db` in the service's writable `STATE_DIRECTORY`
or the Flask instance directory for local development. Keep it outside the
public web root and include it in backups.

## Tests

Run `python3 -m pytest tests/test_scripts_api.py` for the Flask tests.
