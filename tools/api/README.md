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

## Tests

Run `python3 -m pytest tests/test_scripts_api.py` for the Flask tests.
