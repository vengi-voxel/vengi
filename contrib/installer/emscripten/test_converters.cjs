// Run with Playwright and the base URL of the served Emscripten build.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {firefox} = require('playwright');

(async () => {
	const browser = await firefox.launch();
	try {
		for (const [tool, inputs, format] of [
			['voxconvert', ['cube.vengi', '8ontop.vengi'], 'vox'],
			['palconvert', ['palette.png', 'palette-nippon.png'], 'gpl']
		]) {
			const page = await browser.newPage({viewport: {width: 390, height: 844}});
			await page.goto(new URL(tool + '/vengi-' + tool + '.html', process.argv[2]).href);
			await page.waitForSelector('#fileInput[accept]:enabled', {state: 'attached'});
			const convert = async buffer => {
				await page.setInputFiles('#fileInput', {name: inputs[0], mimeType: 'application/octet-stream', buffer});
				await page.click('#filesNext');
				assert.equal(await page.evaluate(() => document.documentElement.scrollWidth), 390);
				await page.selectOption('#formatSelect', format);
				await page.locator('#formatBack').press('Enter');
				await page.click('#filesNext');
				assert.equal(await page.inputValue('#formatSelect'), format);
				await page.click('#formatNext');
				const cards = page.locator('#historyGrid .card');
				const count = await cards.count();
				await page.click('#runStart');
				await cards.nth(count).waitFor();
				const url = await cards.nth(count).getAttribute('data-bloburl');
				await page.click('#runBack');
				await page.click('#formatBack');
				await page.click('#selectedList button');
				await page.waitForSelector('#selectedList button', {state: 'detached'});
				return url && page.evaluate(async url => {
					const bytes = await (await fetch(url)).arrayBuffer();
					return Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)));
				}, url);
			};
			const read = name => fs.readFileSync(__dirname + '/../../../data/tests/' + name);
			const first = await convert(read(inputs[0]));
			const second = await convert(read(inputs[1]));
			assert.ok(first && second, tool);
			assert.notDeepEqual(first, second, tool);
			await page.reload();
			await page.waitForSelector('#fileInput[accept]:enabled', {state: 'attached'});
			assert.deepEqual(await convert(read(inputs[1])), second, tool);
			assert.equal(await convert(Buffer.from('invalid')), null);
			await page.close();
		}
	} finally {
		await browser.close();
	}
})();
