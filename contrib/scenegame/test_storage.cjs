const assert = require('node:assert/strict');
const vm = require('node:vm');
const fs = require('node:fs');
const source = fs.readFileSync(__dirname + '/../installer/emscripten/filesystem.js', 'utf8');
async function restore(error) {
    const Module = {};
    let finish, pending = 0;
    vm.runInNewContext(source, {
        Module, IDBFS: {}, console: {error() {}},
        addRunDependency() { pending++; }, removeRunDependency() { pending--; },
        FS: {mkdirTree() {}, mount() {}, syncfs(populate, done) { finish = done; }}
    });
    Module.preRun[0]();
    assert.equal(pending, 1);
    finish(error);
    assert.equal(await Module.filesystemReady, !error);
    assert.equal(pending, 0);
}
Promise.all([restore(null), restore(new Error('offline'))]).catch(e => { throw e; });
