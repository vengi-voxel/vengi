// Run with node --test contrib/scenegame/test_navigation.cjs
const assert = require('node:assert/strict');
const fs = require('node:fs');
const test = require('node:test');
const vm = require('node:vm');

function player(hostname, search = '', dataset = {}) {
	const html = fs.readFileSync(__dirname + '/../../src/tools/scenegame/scenegame.html', 'utf8');
	const script = html.split('<script>')[1].split('</script>')[0];
	const home = {href: '/', setAttribute() {}};
	const elements = {home, loader: {append() {}}, canvas: {addEventListener() {}, focus() {}}, track: {}, status: {}};
	elements.retry = {hidden: true, focus() {}};
	elements['scene-file'] = {addEventListener() {}, setAttribute() {}};
	const location = {pathname: '/player/', href: 'https://' + hostname + '/', hostname, search, replace(url) { this.redirect = url; }};
	const document = {getElementById: id => elements[id], body: {hasAttribute: () => false, dataset}};
	const page = {document, location, URLSearchParams, navigator: {language: 'en'}};
	vm.runInNewContext(script, page);
	return {player: page.Module, home, location, page, elements};
}

test('hosted metrics start disabled even before the consent script loads', () => {
	assert.equal(player('vengi-voxel.de').player.sceneMetricsEnabled, false);
	assert.equal(player('localhost').player.sceneMetricsEnabled, undefined);
});

test('the menu handles quit for scenes, games have a home link', () => {
	for (const custom of [0, 1]) {
		const {player: app, home, location} = player('vengi-voxel.de');
		assert.equal(home.hidden, false);
		app.onSceneReady(true, custom);
		assert.equal(home.hidden, !custom);
		app.onSceneQuit();
		assert.equal(location.redirect, '/');
	}
});

test('load errors stay visible and other hosts keep control of navigation', () => {
	const hosted = player('vengi-voxel.de');
	hosted.player.onSceneReady(false, 0);
	assert.equal(hosted.home.hidden, false);
	assert.equal(hosted.location.redirect, undefined);
	const local = player('localhost');
	local.player.onSceneReady(true, 1);
	local.player.onSceneQuit();
	assert.equal(local.home.hidden, true);
	assert.equal(local.location.redirect, undefined);
});

test('retry opens the file chooser even with a packaged default scene', () => {
	for (const dataset of [{}, {scene: 'game.vengi'}]) {
		const {player: app, elements, location} = player('localhost', '?scene=bad.vengi', dataset);
		app.onSceneReady(false);
		assert.equal(elements.retry.hidden, false);
		elements.retry.onclick();
		assert.equal(location.redirect, dataset.scene ? '/player/?scene=' : '/player/');
	}
});

function loadAssets(status) {
	const code = fs.readFileSync(__dirname + '/../../src/tools/scenegame/assets.js.in', 'utf8');
	const files = {'/font.ttf': 'scene-assets/123-font.ttf', '/po/de_DE.po': 'scene-assets/456-de_DE.po'};
	const writes = {};
	return new Promise((resolve, reject) => {
		const Module = {onAbort: reject};
		let pending = false;
		vm.runInNewContext(code.replace('@SCENE_ASSETS@', JSON.stringify(files).slice(1, -1)), {
			Module,
			addRunDependency() { pending = true; },
			removeRunDependency() { resolve(writes); },
			FS: {
				mkdirTree(path) { assert.equal(path, '/po'); },
				writeFile(path, bytes) { writes[path] = Buffer.from(bytes).toString(); }
			},
			async fetch(url) {
				assert.ok(pending);
				return {ok: status === 200, status, arrayBuffer: () => Buffer.from(url)};
			}
		});
		Module.preRun[0]();
	});
}

test('the external assets are available at their embedded paths before startup', async () => {
	assert.deepEqual(await loadAssets(200), {
		'/font.ttf': 'scene-assets/123-font.ttf', '/po/de_DE.po': 'scene-assets/456-de_DE.po'
	});
});

test('missing assets stop startup and report the failed URL', async () => {
	await assert.rejects(loadAssets(404), /scene-assets\/.*HTTP 404/);
});

test('opening the player without a scene waits for a local file without fetching one', async () => {
	for (const search of ['', '?scene=']) {
		const {player: app, page, elements} = player('vengi-voxel.de', search, search ? {scene: 'game.vengi'} : {});
		const input = elements['scene-file'];
		let change;
		input.addEventListener = (_, callback) => { change = callback; };
		const requests = [];
		Object.assign(page, {
			URL, addRunDependency() {}, removeRunDependency() {}, FS: {writeFile() {}},
			fetch(url) { requests.push(url.href); }
		});
		app.preRun[0]();
		await new Promise(resolve => setImmediate(resolve));
		assert.deepEqual(requests, []);
		assert.equal(input.hidden, false);
		assert.equal(elements.track.hidden, true);
		assert.equal(elements.status.textContent, 'Open a VENGI scene');
		assert.equal(app.arguments.length, 0);
		input.files = [{name: 'local.vengi', arrayBuffer: async () => new ArrayBuffer(1)}];
		await change();
		assert.deepEqual(Array.from(app.arguments), ['--scene', '/local.vengi', '--scene-source', 'upload:local.vengi']);
		assert.equal(input.hidden, true);
	}
});

test('an explicit scene takes precedence over a packaged default', async () => {
	for (const [search, expected] of [['', 'game.vengi'], ['?scene=other.vengi', 'other.vengi']]) {
		const {player: app, page} = player('localhost', search, {scene: 'game.vengi'});
		Object.assign(page, {
			URL, addRunDependency() {}, removeRunDependency() {}, fetch: async url => ({url: url.href}),
			readScene: async () => new ArrayBuffer(1), FS: {writeFile() {}}
		});
		app.preRun[0]();
		await new Promise(resolve => setImmediate(resolve));
		assert.equal(app.arguments[1], '/' + expected);
		assert.equal(app.sceneSource, 'https://localhost/' + expected);
	}
});

test('a late scene response cannot overwrite a startup failure', async () => {
	const {player: app, page, elements} = player('localhost', '?scene=remote.vengi');
	Object.assign(page, {
		URL, addRunDependency() {}, fetch: async url => ({url: url.href}),
		readScene: async () => new ArrayBuffer(1), FS: {writeFile() {}}
	});
	app.preRun[0]();
	app.onAbort('missing font');
	await new Promise(resolve => setImmediate(resolve));
	assert.match(elements.status.textContent, /missing font/);
	assert.ok(elements['scene-file'].hidden);
});
