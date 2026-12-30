// Run with the Drift Dash player URL. All room connections are intercepted.
const assert = require('node:assert/strict');
const {chromium} = require('playwright-core');

async function test() {
	const browser = await chromium.launch({executablePath: process.env.CHROMIUM, args: ['--enable-unsafe-swiftshader']});
	try {
		const page = await browser.newPage({viewport: {width: 640, height: 420}, isMobile: true, hasTouch: true,
			locale: 'en-GB', serviceWorkers: 'block'});
		await page.addInitScript(() => localStorage.setItem('vengi-performance', 'off'));
		let room;
		await page.routeWebSocket('**/*', socket => {
			room = new URL(socket.url()).pathname;
			socket.close();
		});
		const frames = async () => {
			const n = await page.evaluate(() => MainLoop.currentFrameNumber);
			await page.waitForFunction(t => MainLoop.currentFrameNumber >= t, n + 4);
		};
		await page.goto(process.argv[2]);
		await page.waitForFunction(() => document.getElementById('loader').hidden, null, {timeout: 90000});
		await frames();
		await page.touchscreen.tap(76, 264);
		await frames();
		await page.touchscreen.tap(71, 116);
		await page.waitForFunction(() => document.activeElement.inputMode === 'numeric');
		// IMEs can commit several digits without a single hardware key event.
		await page.keyboard.insertText('4358');
		await frames();
		await page.evaluate(() => document.activeElement.dispatchEvent(
			new InputEvent('input', {inputType: 'deleteContentBackward'})));
		await frames();
		await page.keyboard.insertText('62');
		await frames();
		await page.touchscreen.tap(34, 147);
		await frames();
		assert.equal(room, '/network/rooms/43562');
		assert.equal(await page.locator('input[inputmode=numeric]').count(), 0);
	} finally {
		await browser.close();
	}
}

test().catch(error => { console.error(error); process.exitCode = 1; });
