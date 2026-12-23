#!/usr/bin/env python3
"""Inspect and control scene behaviour trees through a local or forwarded TCP port."""
import argparse
import socket
import struct
import sys
import time

HEADER = struct.Struct('<IB')
WELCOME, DATA = 1, 2
HELP = ('list | zones | show ID [PAGE] | watch ID [PAGE] | break ID NODE | clear ID | pause ID | step ID [MS] | '
        'resume ID | reset ID | zone NAME CONTROL [MS] | set ID KEY VALUE | '
        'add/update ID NODE TYPE [CONDITION [NAME]] | delete ID NODE | quit')


def receive(stream, expected):
    header = stream.read(HEADER.size)
    if len(header) != HEADER.size:
        raise ConnectionError('Debugger disconnected')
    length, kind = HEADER.unpack(header)
    if kind != expected or not 0 < length <= 65536 or (kind == WELCOME and length != 4):
        raise ValueError('Invalid debugger frame')
    payload = stream.read(length)
    if len(payload) != length:
        raise ConnectionError('Truncated debugger frame')
    return payload


def request(sock, stream, command):
    data = command.encode('ascii')
    if not 0 < len(data) <= 1024 or b'\0' in data:
        raise ValueError('Expected 1 to 1024 ASCII bytes')
    sock.sendall(HEADER.pack(len(data), DATA) + data)
    text = receive(stream, DATA).decode('utf-8', errors='replace')
    # Scene names and blackboard values may contain terminal control sequences.
    return ''.join(c if c.isprintable() or c in '\n\t' else '?' for c in text)


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=HELP)
    parser.add_argument('port', type=int)
    parser.add_argument('command', nargs='*', help='Omit for interactive mode')
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error('Expected a TCP port in [1, 65535]')
    with socket.create_connection(('127.0.0.1', args.port), timeout=5) as sock, sock.makefile('rb') as stream:
        receive(stream, WELCOME)
        if not args.command:
            print(HELP)
        while True:
            command = ' '.join(args.command) if args.command else input('ai> ').strip()
            if command in ('quit', 'exit'):
                return
            if not command or command == 'help':
                print(HELP)
                continue
            watch = command.startswith('watch ')
            if watch:
                command = 'show ' + command[6:]
            while True:
                result = request(sock, stream, command)
                if watch and sys.stdout.isatty():
                    print('\033[2J\033[H', end='')
                print(result, flush=True)
                if result.startswith('error:'):
                    if args.command:
                        return 1
                    break
                if not watch:
                    break
                time.sleep(0.2)
            if args.command:
                return


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (KeyboardInterrupt, EOFError):
        pass
    except (OSError, ValueError) as error:
        sys.exit(str(error))
