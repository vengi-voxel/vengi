// Run with node --test contrib/scenegame/test_navigation.cjs
const assert = require('node:assert/strict');
const fs = require('node:fs');
const test = require('node:test');
const vm = require('node:vm');

function player(hostname) {
	const html = fs.readFileSync(__dirname + '/../../src/tools/scenegame/scenegame.html', 'utf8');
	const script = html.split('<script>')[1].split('</script>')[0];
	const home = {href: '/', setAttribute() {}};
	const elements = {home, loader: {append() {}}, canvas: {addEventListener() {}, focus() {}}, track: {}, status: {}};
	elements['scene-file'] = {addEventListener() {}};
	const location = {href: 'https://' + hostname + '/', hostname, replace(url) { this.redirect = url; }};
	const document = {getElementById: id => elements[id], body: {hasAttribute: () => false, dataset: {}}};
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

test('a late scene response cannot overwrite a startup failure', async () => {
	const {player: app, page, elements} = player('localhost');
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
