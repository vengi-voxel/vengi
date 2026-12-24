import assert from "node:assert/strict";
import {readFileSync} from "node:fs";
import {webcrypto} from "node:crypto";
import {test} from "node:test";
import {runInNewContext} from "node:vm";
import {buildSync} from "esbuild";

const loader = readFileSync("../../src/tools/scenegame/loader.html", "utf8").split("<script>")[1].split("</script>")[0];
const bundle = buildSync({entryPoints: ["activity.js"], bundle: true, write: false}).outputFiles[0].text;

async function launch(instance, frame, game = "example") {
	const origin = "https://123456789012345678.discordsays.com";
	const location = new URL(origin + "/?platform=desktop&frame_id=" + frame + "&instance_id=" + instance);
	let receive, handshake, scene;
	const parent = {
		postMessage(message) {
			handshake = message;
			const data = {v: 1, config: {api_endpoint: "//discord.com/api", environment: "production"}};
			queueMicrotask(() => receive({origin: "https://discord.com",
				data: [1, {cmd: "DISPATCH", evt: "READY", nonce: null, data}]}));
		},
	};
	const window = {location, parent, addEventListener: (_, listener) => receive = listener};
	const fetch = async path => {
		scene = path;
		return new Response(new Uint8Array(1));
	};
	const script = await new Promise((append, reject) => {
		const status = {set textContent(text) { if (text.startsWith("Could not")) reject(new Error(text)); }};
		const document = {body: {append, dataset: {scene: game}}, createElement: () => ({}),
			getElementById: id => id === "status" ? status : new EventTarget()};
		runInNewContext(loader + bundle, {window, location, document, fetch, crypto: webcrypto,
			TextEncoder, URLSearchParams, setTimeout, clearTimeout});
	});
	assert.equal(handshake[0], 0);
	assert.equal(handshake[1].client_id, "123456789012345678");
	assert.equal(scene, "/.proxy/" + game + ".vengi");
	assert.equal(script.src, "/.proxy/vengi-scenegame.js");
	assert.equal(window.Module.locateFile("player.wasm"), "/.proxy/player.wasm");
	const args = window.Module.arguments;
	assert.ok(args.includes(origin + "/.proxy/api/highscore"));
	const room = args[args.indexOf("--connect") + 1];
	assert.match(room, /^\/\.proxy\/network\/activities\/[a-f0-9]{64}$/);
	return room;
}

test("Discord frames share a room only within the same instance", async () => {
	const room = await launch("first", "a");
	assert.equal(room, await launch("first", "b"));
	assert.notEqual(room, await launch("second", "c"));
	await launch("third", "d", "other-scene");
});


test("Scene download reports real byte counts and then returns to busy mode", async () => {
	const values = [];
	const bar = {
		style: {setProperty() {}, removeProperty() {}},
		setAttribute(name, value) { values.push(value); },
		removeAttribute() { values.push(null); },
	};
	const read = runInNewContext(loader + "readScene", {
		document: {getElementById: () => bar}, window: {TransformStream}, TransformStream, Response,
	});
	const body = new ReadableStream({start(s) {
		s.enqueue(Uint8Array.of(1));
		s.enqueue(Uint8Array.of(2, 3, 4));
		s.close();
	}});
	const result = await read(new Response(body, {headers: {"Content-Length": "4"}}));
	assert.deepEqual([...new Uint8Array(result)], [1, 2, 3, 4]);
	assert.deepEqual(values, [25, 100, null]);
});
