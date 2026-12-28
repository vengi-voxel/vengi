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
	const location = {hostname, replace(url) { this.redirect = url; }};
	const document = {getElementById: id => elements[id], body: {hasAttribute: () => false, dataset: {}}};
	const page = {document, location, URLSearchParams, navigator: {language: 'en'}};
	vm.runInNewContext(script, page);
	return {player: page.Module, home, location};
}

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
