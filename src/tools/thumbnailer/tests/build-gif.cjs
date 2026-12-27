// Run with Playwright against the served Emscripten thumbnailer.
const {chromium} = require('playwright');
const assert = require('node:assert/strict');
const path = require('node:path');

(async () => {
    const browser = await chromium.launch({executablePath: process.env.CHROMIUM, args: ['--enable-unsafe-swiftshader']});
    try {
        const page = await browser.newPage();
        await page.goto(process.argv[2]);
        await page.waitForFunction(() => window.crossOriginIsolated && typeof ready !== 'undefined' && ready);
        await page.setInputFiles('#file', path.resolve(__dirname, '../../../../data/tests/robo.vox'));
        await page.selectOption('#mode', 'build');
        await page.selectOption('#size', '128');
        await page.fill('#seconds', '1');
        await page.click('#run');
        await page.waitForFunction(() => document.querySelector('#download').href.startsWith('blob:'));
        const result = await page.evaluate(async () => {
            const gif = await fetch(document.querySelector('#download').href);
            const decoder = new ImageDecoder({type: 'image/gif', data: await gif.arrayBuffer()});
            await decoder.tracks.ready;
            const count = decoder.tracks.selectedTrack.frameCount;
            const ctx = new OffscreenCanvas(128, 128).getContext('2d', {willReadFrequently: true});
            const frames = new Set();
            for (let frameIndex = 0; frameIndex < count; ++frameIndex) {
                const {image} = await decoder.decode({frameIndex});
                ctx.clearRect(0, 0, 128, 128);
                ctx.drawImage(image, 0, 0);
                image.close();
                const pixels = ctx.getImageData(0, 0, 128, 128).data;
                frames.add(pixels.reduce((sum, value, i) => i % 4 === 3 ? sum : sum + value, 0));
            }
            decoder.close();
            return {count, distinct: frames.size};
        });
        assert.ok(result.count > 1 && result.distinct > 1, JSON.stringify(result));
    } finally {
        await browser.close();
    }
})();
