# Clover Green

[Play Clover Green in the browser](https://vengi-voxel.de/scenes/vengi-scenegame.html?scene=clover-green.vengi).
Use **Quick round** for local play or **Multiplayer** to join a browser room.
Choose a hole by clicking its picture or its name. A gold border marks each
selected hole. In the 3D course overview, only the current hole stays in color.
The 17 holes have par 2 or 3 and each has at least one power-up. On Sluice Hop, time the jump through the
wheel or take the pier. On Split Shield, choose between the rotating gate and
the narrow strip beside the sand. Watch for reversing karts on Pit Lane Panic.

Red bumpers and angled spring rails kick the ball back on contact. The **Place Bumper**
power-up adds a blue bumper. Use the wedge to jump over these obstacles.
Arrow pads accelerate the ball even on a fast approach. Jump pads set the
launch speed, so aim for the center of the arrows to line up the landing.

On Clover Green, putt between the tunnel lamps. Big Top Loop rewards a fast,
straight shot through the loop and offers a slower route through the sand.
On Prism Pinball, the gold kickout launches the ball towards the moving paddles.
In Pocket Funnel, the ball rolls towards the centre once it drops below the rim.

When loading a round from the previous course layouts, completed holes keep
their scores. An unfinished hole starts again at its new tee.

Launch Clover Green in the standalone scene player from the repository root.

```sh
make run-minigolf
```

For an existing scene, launch `build/scenegame/vengi-scenegame --scene clover-green.vengi`. **Esc** closes the launcher.

To edit the scene, generate it separately.

```sh
build/voxconvert/vengi-voxconvert \
  --script 'data/minigolf/clover-green.lua data/minigolf/putt.lua' \
  --output clover-green.vengi
```

Open the scene in VoxEdit and select **Play**. Confirm that you want to run the scene script when prompted. **Stop** or **Esc** discards the play session and returns to the editor. For a physics preview using the editor camera, use **Physics simulation** in the **Game mode** panel.

For a TCP match, generate the scene once and open the same file on each computer.
Choose **Multiplayer** in the standalone player or in VoxEdit's **Game View**.

1. On the host, set **Max players** to 2, 3 or 4, including the host. Enter a local bind address and port and choose **Host**.
   Use `127.0.0.1` for two instances on the same machine or `0.0.0.0` to
   accept connections from your local network.
2. On each guest, enter the host's address and the same port and choose
   **Connect**. The lobby shows the assigned ball color when the guest joins.
3. The host chooses the courses and starts the round once at least one guest
   has joined. Each connection controls one ball, with up to three guests.
   Choose **Main menu** to close the connection and return to the main menu. If a guest disconnects
   during a round, the group returns to the lobby.

You can also configure a connection when launching the standalone player.

```sh
build/scenegame/vengi-scenegame --scene clover-green.vengi --host 14000 --bind 0.0.0.0
build/scenegame/vengi-scenegame --scene clover-green.vengi --connect HOST_ADDRESS:14000
```

## Browser rooms

Install Python 3.10 or later and the `websockets` Python package (version 13 or later). Run `make server-minigolf-browser BUILDTYPE=Release` to build the player and course catalog and start the local relay. Open `http://127.0.0.1:8080/vengi-scenegame.html`.

Under **Multiplayer**, the host sets **Max players**, enters a room code and chooses **Host**. Guests open the same player, enter the same code and choose **Connect**. The host can start the round once a guest joins. A brief interruption reconnects the browser to the same room and player slot. Closing the room or reloading the page ends that browser's session.

To serve the files on another machine, start `contrib/network/websocket_gateway.py --directory build/emscripten/scenegame --bind ADDRESS --port PORT`. Use HTTPS for browser access over a remote network. The relay and the player use the same origin by default. For a separate relay, set `?relay=https://RELAY/network` in the player URL and allow the player's origin with the gateway's `--origin` option.
