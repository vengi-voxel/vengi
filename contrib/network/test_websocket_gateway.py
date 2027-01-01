"""Exercise browser game rooms without a SceneGame build."""
import asyncio
import tempfile
import unittest

from websockets.asyncio.client import connect
from websockets.asyncio.server import serve
from websockets.exceptions import ConnectionClosed

from websocket_gateway import DATA, JOINED, LEFT, ROSTER, ROUTED, WELCOME, Gateway, PEER, frame


class GatewayTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.gateway = Gateway(self.directory.name, grace=1)
        self.server = await serve(self.gateway.handle, '127.0.0.1', 0,
                                  process_request=self.gateway.request)
        self.endpoint = 'ws://127.0.0.1:' + str(self.server.sockets[0].getsockname()[1])
        self.sockets = []

    async def asyncTearDown(self):
        await asyncio.gather(*(socket.close() for socket in self.sockets))
        self.server.close()
        await self.server.wait_closed()
        self.directory.cleanup()

    async def join(self, token, host=False):
        socket = await connect(f'{self.endpoint}/network/rooms/12345?host={int(host)}&token={token * 32}')
        self.sockets.append(socket)
        return socket

    async def room(self):
        host = await self.join('a', host=True)
        self.assertEqual(await host.recv(), frame(WELCOME, PEER.pack(0)))
        guest = await self.join('b')
        self.assertEqual(await guest.recv(), frame(WELCOME, PEER.pack(1)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(1)))
        return host, guest

    async def player(self, token, name, host=False):
        url = f'{self.endpoint}/network/rooms/12345?host={int(host)}&token={token * 32}&roster=1'
        socket = await connect(url, additional_headers={'X-Vengi-Player': name})
        self.sockets.append(socket)
        return socket

    async def test_roster_uses_proxy_identity_and_tracks_reconnects(self):
        host = await self.player('a', 'Spoof', True)
        self.assertEqual(await host.recv(), frame(WELCOME, PEER.pack(0)))
        anonymous = PEER.pack(0) + bytes([0])
        self.assertEqual(await host.recv(), frame(ROSTER, anonymous))
        self.gateway.trust_player_header = True
        guest = await self.player('b', 'Milo23')
        self.assertEqual(await guest.recv(), frame(WELCOME, PEER.pack(1)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(1)))
        both = frame(ROSTER, anonymous + PEER.pack(1) + bytes([6]) + b'Milo23')
        for client in (host, guest):
            self.assertEqual(await client.recv(), both)
        await self.drop(guest, lambda: self.gateway.rooms[12345].clients[1].channel is None)
        self.assertEqual(await host.recv(), frame(ROSTER, anonymous))
        guest = await self.player('b', 'invalid name')
        self.assertEqual(await guest.recv(), frame(WELCOME, PEER.pack(1)))
        for client in (host, guest):
            self.assertEqual(await client.recv(), frame(ROSTER, anonymous + PEER.pack(1) + bytes([0])))
        await guest.close()
        self.assertEqual(await host.recv(), frame(ROSTER, anonymous))
        self.assertEqual(await host.recv(), frame(LEFT, PEER.pack(1)))

    async def activity(self, instance, token):
        socket = await connect(f'{self.endpoint}/network/activities/{instance * 64}?token={token * 32}')
        self.sockets.append(socket)
        return socket

    async def test_activity_isolation_and_host_reconnect(self):
        host = await self.activity('1', 'a')
        other = await self.activity('2', 'b')
        guest = await self.activity('1', 'c')
        self.assertEqual(await host.recv(), frame(WELCOME, PEER.pack(0)))
        self.assertEqual(await other.recv(), frame(WELCOME, PEER.pack(0)))
        self.assertEqual(await guest.recv(), frame(WELCOME, PEER.pack(1)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(1)))
        await self.drop(host, lambda: self.gateway.rooms['1' * 64].host.channel is None)
        host = await self.activity('1', 'a')
        self.assertEqual(await host.recv(), frame(WELCOME, PEER.pack(0)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(1)))
        await guest.send(frame(DATA, b'shot'))
        self.assertEqual(await host.recv(), frame(ROUTED, PEER.pack(1) + b'shot'))

    async def eventually(self, condition):
        for _ in range(100):
            if condition():
                return
            await asyncio.sleep(0.005)
        self.fail('Relay did not update its room state')

    async def drop(self, socket, disconnected):
        socket.transport.abort()
        await self.eventually(disconnected)

    async def test_guest_reconnects_with_same_peer(self):
        host, guest = await self.room()
        await guest.send(frame(DATA, b'shot'))
        self.assertEqual(await host.recv(), frame(ROUTED, PEER.pack(1) + b'shot'))
        await self.drop(guest, lambda: self.gateway.rooms[12345].clients[1].channel is None)
        duplicate = await self.join('c', host=True)
        with self.assertRaises(ConnectionClosed):
            await duplicate.recv()
        guest = await self.join('b')
        self.assertEqual(await guest.recv(), frame(WELCOME, PEER.pack(1)))
        await host.send(frame(ROUTED, PEER.pack(1) + b'snapshot'))
        self.assertEqual(await guest.recv(), frame(DATA, b'snapshot'))
        await guest.close()
        self.assertEqual(await host.recv(), frame(LEFT, PEER.pack(1)))

    async def test_host_reconnects_with_existing_guests(self):
        host, guest = await self.room()
        await self.drop(host, lambda: self.gateway.rooms[12345].host.channel is None)
        host = await self.join('a', host=True)
        self.assertEqual(await host.recv(), frame(WELCOME, PEER.pack(0)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(1)))
        await guest.send(frame(DATA, b'next'))
        self.assertEqual(await host.recv(), frame(ROUTED, PEER.pack(1) + b'next'))
        await self.drop(guest, lambda: self.gateway.rooms[12345].clients[1].channel is None)
        self.assertEqual(await asyncio.wait_for(host.recv(), 3), frame(LEFT, PEER.pack(1)))
        await host.close()
        await self.eventually(lambda: 12345 not in self.gateway.rooms)

    async def test_batch_keeps_routes_and_order(self):
        host, first = await self.room()
        second = await self.join('c')
        self.assertEqual(await second.recv(), frame(WELCOME, PEER.pack(2)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(2)))
        await host.send(frame(ROUTED, PEER.pack(1) + b'first') +
                        frame(ROUTED, PEER.pack(2) + b'second') +
                        frame(ROUTED, PEER.pack(0xffffffff) + b'end'))
        for guest, expected in [(first, b'first'), (second, b'second')]:
            self.assertEqual(await guest.recv(), frame(DATA, expected))
            self.assertEqual(await guest.recv(), frame(DATA, b'end'))

    async def test_invalid_guest_frame_leaves_room_available(self):
        host, guest = await self.room()
        await guest.send(frame(DATA, b'invalid\x00payload'))
        with self.assertRaises(ConnectionClosed):
            await guest.recv()
        self.assertEqual(await host.recv(), frame(LEFT, PEER.pack(1)))
        guest = await self.join('c')
        self.assertEqual(await guest.recv(), frame(WELCOME, PEER.pack(2)))
        self.assertEqual(await host.recv(), frame(JOINED, PEER.pack(2)))


if __name__ == '__main__':
    unittest.main()
