// Run against a SceneGame page with data-landscape and a playable scene.
const assert = require('node:assert/strict');
const {chromium} = require('playwright-core');

async function checkSize(page, viewport) {
	await page.setViewportSize(viewport);
	await page.waitForFunction(() => {
		const canvas = document.querySelector('#canvas');
		return canvas.clientWidth === innerWidth && canvas.clientHeight === innerHeight &&
			Math.abs(canvas.width - innerWidth * devicePixelRatio) <= 1 &&
			Math.abs(canvas.height - innerHeight * devicePixelRatio) <= 1;
	}, null, {timeout: 10000});
	assert.equal(await page.locator('#rotate').isVisible(), viewport.height > viewport.width);
}

async function test() {
	const browser = await chromium.launch({executablePath: process.env.CHROMIUM, args: ['--enable-unsafe-swiftshader']});
	try {
		const portrait = {width: 384, height: 854};
		const landscape = {width: 810, height: 384};
		const page = await browser.newPage({viewport: portrait, deviceScaleFactor: 1.5, isMobile: true, hasTouch: true});
		// Hold startup until the browser has entered fullscreen, before SDL creates its window.
		let release;
		const ready = new Promise(resolve => { release = resolve; });
		await page.route('**/*.wasm', async route => {
			await ready;
			await route.continue();
		});
		await page.goto(process.argv[2], {waitUntil: 'domcontentloaded'});
		await page.locator('#rotate button').tap();
		await page.waitForFunction(() => document.fullscreenElement !== null);
		release();
		await page.waitForFunction(() => document.querySelector('#loader').hidden, null, {timeout: 90000});
		await checkSize(page, landscape);
		assert.ok(await page.evaluate(() => !!document.fullscreenElement));
		await checkSize(page, portrait);
		await checkSize(page, landscape);
		await page.evaluate(() => document.exitFullscreen());
		await checkSize(page, {width: 754, height: 340});
	} finally {
		await browser.close();
	}
}

test().catch(error => {
	console.error(error);
	process.exitCode = 1;
});
