#!/usr/bin/env python3
"""Serve a Vengi WebAssembly build and relay bounded game-room messages."""
import argparse
import asyncio
from dataclasses import dataclass, field
from http import HTTPStatus
import mimetypes
import os
from pathlib import Path
import re
import signal
import struct
from urllib.parse import parse_qs, unquote, urlsplit

from websockets.asyncio.server import serve
from websockets.exceptions import ConnectionClosed

WELCOME, DATA, JOINED, LEFT, ROUTED, ROSTER = range(1, 7)
MAX_FRAME = 65536
MAX_QUEUE = 262144
MAX_PEERS = 15
ACTIVITY = re.compile(r'/network/activities/([0-9a-f]{64})')
HEADER = struct.Struct('<IB')
PEER = struct.Struct('<I')


def frame(kind, payload):
    return HEADER.pack(len(payload), kind) + payload


class InvalidFrame(Exception):
    pass


async def frames(socket):
    pending = bytearray()
    async for message in socket:
        if not isinstance(message, bytes) or len(pending) + len(message) > MAX_QUEUE:
            raise InvalidFrame('Expected bounded binary messages')
        pending.extend(message)
        while len(pending) >= HEADER.size:
            length, kind = HEADER.unpack_from(pending)
            if length > MAX_FRAME + (4 if kind == ROUTED else 0):
                raise InvalidFrame('Frame exceeds payload limit')
            if len(pending) < HEADER.size + length:
                break
            payload = bytes(pending[HEADER.size:HEADER.size + length])
            del pending[:HEADER.size + length]
            yield kind, payload
    if pending:
        raise InvalidFrame('Truncated frame')


class Channel:
    def __init__(self, socket, roster=False, tag=b""):
        self.roster = roster
        self.tag = tag
        self.socket = socket
        self.queue = asyncio.Queue()
        self.queued = 0
        self.writer = asyncio.create_task(self.write())

    def enqueue(self, message):
        if self.queued + len(message) > MAX_QUEUE:
            return False
        self.queued += len(message)
        self.queue.put_nowait(message)
        return True

    async def write(self):
        try:
            while True:
                message = await self.queue.get()
                try:
                    await self.socket.send(message)
                finally:
                    self.queued -= len(message)
        except ConnectionClosed:
            pass

    async def stop(self):
        self.writer.cancel()
        await asyncio.gather(self.writer, return_exceptions=True)


@dataclass
class Slot:
    token: str
    channel: Channel | None = None
    expiry: asyncio.TimerHandle | None = None


@dataclass
class Room:
    host: Slot
    clients: dict = field(default_factory=dict)
    departed: list = field(default_factory=list)
    next_peer: int = 1

    def publish_roster(self):
        members = [(peer, slot.channel) for peer, slot in [(0, self.host), *self.clients.items()]
                   if slot.channel]
        # Send only on membership changes, never in the gameplay stream.
        packet = frame(ROSTER, b''.join(PEER.pack(peer) + bytes([len(channel.tag)]) + channel.tag
                                        for peer, channel in members))
        for _, channel in members:
            if channel.roster and not channel.enqueue(packet):
                asyncio.create_task(channel.socket.close(1013, 'Roster queue exceeded'))


class Gateway:
    def __init__(self, directory, origins=(), max_rooms=128, max_connections=256, grace=15, trust_player_header=False):
        self.trust_player_header = trust_player_header
        self.directory = Path(directory).resolve()
        self.origins = set(origins)
        self.max_rooms = max_rooms
        self.max_connections = max_connections
        self.grace = grace
        self.connections = 0
        self.rooms = {}

    @staticmethod
    def headers(response):
        response.headers['Cross-Origin-Opener-Policy'] = 'same-origin'
        response.headers['Cross-Origin-Embedder-Policy'] = 'require-corp'
        response.headers['Cross-Origin-Resource-Policy'] = 'same-origin'
        response.headers['Cache-Control'] = 'no-store'
        return response

    def request(self, connection, request):
        path = urlsplit(request.path).path
        upgrade = request.headers.get('Upgrade', '').lower() == 'websocket'
        if upgrade:
            origin = request.headers.get('Origin')
            host = request.headers.get('Host')
            if origin and origin not in self.origins and urlsplit(origin).netloc != host:
                return self.headers(connection.respond(HTTPStatus.FORBIDDEN, 'Origin is not allowed'))
            if self.connections >= self.max_connections:
                return self.headers(connection.respond(HTTPStatus.SERVICE_UNAVAILABLE, 'Connection limit reached'))
            if ACTIVITY.fullmatch(path):
                return None
            if path.startswith('/network/rooms/'):
                code = path.removeprefix('/network/rooms/')
                if 1 <= len(code) <= 5 and code.isascii() and code.isdecimal() and 0 < int(code) <= 65535:
                    return None
            return self.headers(connection.respond(HTTPStatus.NOT_FOUND, 'Unknown network endpoint'))
        file = (self.directory / unquote(path).lstrip('/')).resolve()
        if file.is_dir():
            file = (file / 'index.html').resolve()
        if not file.is_relative_to(self.directory):
            return self.headers(connection.respond(HTTPStatus.FORBIDDEN, 'Invalid file path'))
        if not file.is_file():
            return self.headers(connection.respond(HTTPStatus.NOT_FOUND, 'File not found'))
        response = connection.respond(HTTPStatus.OK, '')
        response.body = file.read_bytes()
        del response.headers['Content-Type']
        del response.headers['Content-Length']
        response.headers['Content-Type'] = mimetypes.guess_type(file.name)[0] or 'application/octet-stream'
        response.headers['Content-Length'] = str(len(response.body))
        return self.headers(response)

    async def expire(self, code, room, identity, slot):
        if self.rooms.get(code) is not room or slot.channel:
            return
        if identity == 0:
            del self.rooms[code]
            clients = list(room.clients.values())
            for client in clients:
                if client.expiry:
                    client.expiry.cancel()
            await asyncio.gather(*(client.channel.socket.close(1001, 'Room host left')
                                   for client in clients if client.channel))
        elif room.clients.pop(identity, None) is slot:
            if not room.host.channel:
                room.departed.append(identity)
            elif not room.host.channel.enqueue(frame(LEFT, PEER.pack(identity))):
                await room.host.channel.socket.close(1013, 'Host queue exceeded')

    async def room(self, socket, code, hosting, token):
        room = self.rooms.get(code)
        identity = 0
        new_guest = False
        if hosting:
            if room is None and len(self.rooms) < self.max_rooms:
                room = Room(Slot(token))
                self.rooms[code] = room
            slot = room.host if room and room.host.token == token else None
        else:
            slot = None
            if room:
                for identity, client in room.clients.items():
                    if client.token == token:
                        slot = client
                        break
                if slot is None and room.host.channel and len(room.clients) < MAX_PEERS and room.next_peer < 2**31:
                    identity = room.next_peer
                    room.next_peer += 1
                    slot = room.clients[identity] = Slot(token)
                    new_guest = True
        if slot is None:
            await socket.close(1008, 'Room unavailable, occupied or full')
            return
        if slot.channel:
            await socket.close(1013, 'Previous connection is still open')
            return
        if slot.expiry:
            slot.expiry.cancel()
            slot.expiry = None
        tag = b''
        if self.trust_player_header and isinstance(code, int):
            names = socket.request.headers.get_all('X-Vengi-Player')
            if len(names) == 1 and re.fullmatch('[A-Za-z0-9]{3,16}', names[0]):
                tag = names[0].encode('ascii')
        query = parse_qs(urlsplit(socket.request.path).query)
        channel = slot.channel = Channel(socket, query.get('roster') == ['1'], tag)
        channel.enqueue(frame(WELCOME, PEER.pack(identity)))
        if hosting:
            for peer in room.departed:
                channel.enqueue(frame(LEFT, PEER.pack(peer)))
            room.departed.clear()
            for peer in room.clients:
                channel.enqueue(frame(JOINED, PEER.pack(peer)))
        if new_guest and not room.host.channel.enqueue(frame(JOINED, PEER.pack(identity))):
            await socket.close(1013, 'Host queue exceeded')
        try:
            room.publish_roster()
            async for kind, payload in frames(socket):
                if hosting:
                    if kind != ROUTED or not 4 < len(payload) <= MAX_FRAME + 4 or b'\x00' in payload[4:]:
                        raise InvalidFrame('Host must send routed data')
                    target, = PEER.unpack_from(payload)
                    if target != 0xFFFFFFFF and target not in room.clients:
                        if 0 < target < room.next_peer:
                            continue  # A disconnect can race an already queued host message.
                        raise InvalidFrame('Unknown target peer')
                    recipients = list(room.clients.values()) if target == 0xFFFFFFFF else [room.clients[target]]
                    message = frame(DATA, payload[4:])
                    for recipient in recipients:
                        if recipient.channel and not recipient.channel.enqueue(message):
                            await recipient.channel.socket.close(1013, 'Client queue exceeded')
                else:
                    if kind != DATA or not payload or b'\x00' in payload:
                        raise InvalidFrame('Clients can only send data to their host')
                    if room.host.channel and not room.host.channel.enqueue(frame(ROUTED, PEER.pack(identity) + payload)):
                        await room.host.channel.socket.close(1013, 'Host queue exceeded')
                        break
        except InvalidFrame as error:
            await socket.close(1002, str(error))
        except ConnectionClosed:
            pass
        finally:
            await channel.stop()
            slot.channel = None
            if self.rooms.get(code) is room and slot.channel is None:
                if identity or socket.close_code == 1006:
                    room.publish_roster()
                if socket.close_code == 1006:
                    loop = asyncio.get_running_loop()
                    slot.expiry = loop.call_later(self.grace,
                        lambda: asyncio.create_task(self.expire(code, room, identity, slot)))
                else:
                    await self.expire(code, room, identity, slot)

    async def handle(self, socket):
        if self.connections >= self.max_connections:
            await socket.close(1013, 'Connection limit reached')
            return
        self.connections += 1
        try:
            request = urlsplit(socket.request.path)
            query = parse_qs(request.query)
            tokens = query.get('token', [])
            token = tokens[0] if len(tokens) == 1 else ''
            if len(token) != 32 or any(ch not in '0123456789abcdef' for ch in token):
                await socket.close(1008, 'A room requires a session token')
                return
            activity = ACTIVITY.fullmatch(request.path)
            if activity:
                code = activity[1]
                room = self.rooms.get(code)
                hosting = room is None or room.host.token == token
            else:
                code = int(request.path.rsplit('/', 1)[1])
                hosting = query.get('host') == ['1']
            await self.room(socket, code, hosting, token)
        except (ConnectionClosed, OSError):
            pass
        finally:
            self.connections -= 1


async def run(args):
    gateway = Gateway(args.directory, args.origin, args.max_rooms, args.max_connections,
                      trust_player_header=args.trust_player_header)
    done = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGINT, signal.SIGTERM):
        try:
            loop.add_signal_handler(sig, done.set)
        except NotImplementedError:
            pass
    async with serve(gateway.handle, args.bind, args.port, process_request=gateway.request,
                     max_size=MAX_QUEUE, max_queue=4, write_limit=32768, close_timeout=2) as server:
        print('PORT=' + str(server.sockets[0].getsockname()[1]), flush=True)
        await done.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', type=Path, required=True)
    parser.add_argument('--bind', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8080)
    parser.add_argument('--origin', action='append', default=[])
    parser.add_argument('--max-rooms', type=int, default=128)
    parser.add_argument('--max-connections', type=int, default=256)
    args = parser.parse_args()
    # Enable only behind a reverse proxy which overwrites the header on every upgrade.
    args.trust_player_header = os.environ.get('VENGI_TRUST_PLAYER_HEADER') == '1'
    if args.trust_player_header and args.bind not in ('127.0.0.1', '::1'):
        parser.error('Trusted player headers require a loopback listener')
    if not 0 <= args.port <= 65535:
        parser.error('Invalid port')
    if args.max_rooms < 1 or args.max_connections < 1:
        parser.error('Limits must be positive')
    asyncio.run(run(args))


if __name__ == '__main__':
    main()
