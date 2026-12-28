# SceneGame web distribution

The distribution packages compress JavaScript, WASM and VENGI files with
`gzip -9n`. Use the original build for local previews.

Configure the web server to serve precompressed assets at their original
URLs. With Nginx, enable `gzip_static always;`, `gunzip on;` and
`gzip_vary on;` in the server block. Let the static handler resolve
requests for the original URLs. A `try_files $uri $uri/ =404` check would
reject them before gzip_static can look for the compressed file.

In game projects using `contrib/scenegame.mk`, `make deploy` and
`make deploy-web` compress before SFTP. For manual publication, use
`make web-dist` or `make discord-dist` and publish the corresponding
`build/web-dist/` or `build/discord-dist/` tree.

By default, `make deploy-web` uploads a standalone player. To share a
player between games on one host, set `DEPLOY_ROOT` to the absolute SFTP
path of the document root in your local `config.mk`. The SFTP account
needs write access to the shared directories and permission to
create symbolic links. The browser HTML references the JS and WASM pair
under `/player/<content hash>/`. The loader finds the WASM next to itself.
The service worker retains its URL in the game directory for its scope.
Keep old player versions until clients using older HTML no longer need them.
Discord uses a separate single-threaded build behind the activity proxy.

In the standard player, Quit and Escape close the player. On vengi-voxel.de, quitting also
returns to the homepage. Games using their own menus can call
`g_ui.leaveGame()` and have a home link in the browser. A custom web shell
can handle a successful exit through `Module.onSceneQuit`.

Run `node --test contrib/scenegame/test_navigation.cjs` to check the web
shell's navigation callbacks.
