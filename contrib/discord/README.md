# Discord Activities

Build a scene with the single-threaded WebAssembly player from the repository
root. Install Node.js 20+, npm and Ninja first.

```sh
make discord-activity ACTIVITY_SCENE=path/to/example.vengi ACTIVITY_TITLE="Example"
```

Serve `build/discord/site/` over HTTPS. Set `ACTIVITY_DIR` to change the output directory.

To include your own legal pages, put both `terms.html` and `privacy.html`
in `contrib/discord/` before building. Git ignores these files. You can use
`@TITLE@` for the activity name and link to `legal.css` for styling.

## Setup

1. Enable **Activities** in the [Discord Developer Portal](https://discord.com/developers/applications).
   In **General Information**, link to your public terms of service and privacy policy.
   Leave **Linked Roles Verification URL** empty. The game has no role verification flow.
2. Configure [URL mappings](https://docs.discord.com/developers/activities/development-guides/local-development)
   in the order shown below, with the root prefix last. The example uses
   `https://example.org/activity/` for the site.
3. Run the updated [WebSocket gateway](../network/websocket_gateway.py) with
   `--origin https://<application-id>.discordsays.com` in addition to any
   existing origins. Forward WebSocket upgrades for `/network/activities/`
   to the gateway, preserving the path and query string.
4. Enable **Developer Mode** in Discord under **User Settings > Advanced**.
   Join a voice channel and launch the Activity from the App Launcher.
   Wait for the other players to join before starting.

| Prefix | Target |
| --- | --- |
| `/api/highscore` | `example.org/api/highscore` |
| `/network` | `example.org/network` |
| `/` | `example.org/activity` |

The first connection hosts the round. Other players in the same
[Activity instance](https://docs.discord.com/developers/activities/development-guides/multiplayer-experience)
join automatically. Closing the host ends the room. The room key groups
players without verifying Discord identities. No OAuth secrets are required.

## Tests

After building, run `npm --prefix contrib/discord test` for the SDK handshake
and proxy paths, and `python3 -m unittest discover -s contrib/network` for
room isolation and reconnection.
