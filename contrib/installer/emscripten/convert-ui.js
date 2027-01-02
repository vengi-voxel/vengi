function log(msg) { appendOutput(msg); console.log(msg); }
var THEME_KEY = 'vengi-theme';

function systemTheme() {
    return window.matchMedia('(prefers-color-scheme: light)').matches ? 'bright' : 'dark';
}

function applyTheme(theme) {
    /* null => follow prefers-color-scheme (same source as SDL_GetSystemTheme) */
    if (!theme) {
        document.documentElement.removeAttribute('data-theme');
        try { localStorage.removeItem(THEME_KEY); } catch (e) { }
        return;
    }
    document.documentElement.setAttribute('data-theme', theme);
    try { localStorage.setItem(THEME_KEY, theme); } catch (e) { }
}

function toggleTheme() {
    var forced = document.documentElement.getAttribute('data-theme');
    if (!forced) {
        applyTheme(systemTheme() === 'bright' ? 'dark' : 'bright');
    } else if (forced === 'bright') {
        applyTheme('dark');
    } else {
        applyTheme(null);
    }
    try { if (window.lucide && lucide.createIcons) lucide.createIcons(); } catch (e) { }
}

function initThemeToggle() {
    var btn = document.getElementById('themeToggle');
    if (!btn) return;
    btn.addEventListener('click', function (e) {
        e.preventDefault();
        toggleTheme();
    });
}


var selectedFiles = [];

function humanFileSize(bytes) {
    if (!bytes) return '0 B';
    var i = Math.floor(Math.log(bytes) / Math.log(1024));
    return (bytes / Math.pow(1024, i)).toFixed(i > 0 ? 1 : 0) + ' ' + ['B', 'KB', 'MB', 'GB', 'TB'][i];
}

function toggleButton(id, enabled, tooltip) {
    var btn = document.getElementById(id);
    if (!btn) return;
    btn.disabled = !enabled;
    btn.classList.toggle('disabled', !enabled);
    btn.title = (tooltip && !enabled) ? tooltip : '';
}

function updateFileBadge() {
    var badge = document.getElementById('fileCountBadge');
    if (!badge) return;
    var count = selectedFiles.length;
    var total = selectedFiles.reduce(function (s, f) { return s + (f.size || 0); }, 0);
    badge.textContent = count ? count + ' file' + (count > 1 ? 's' : '') + ' • ' + humanFileSize(total) : '0';
    toggleButton('filesNext', count > 0, 'Select at least one file to continue');
}

function updateDownloadsButton() {
    var count = document.getElementById('historyGrid')?.querySelectorAll('.card').length || 0;
    toggleButton('clearDownloadsBtn', count > 0, 'No downloads to clear');
}

function addFilesToSelection(fileList) {
    const rejected = VengiConvertFileFilter.mergeAcceptedFiles(fileList, selectedFiles, { log: log });
    document.getElementById('rejectedFiles').textContent = rejected.length ? 'Unsupported file type: ' + rejected.join(', ') : '';
    renderSelectedFiles();
}

function removeSelectedFileAt(index) {
    if (index >= 0 && index < selectedFiles.length) {
        selectedFiles.splice(index, 1);
        renderSelectedFiles();
    }
}

function renderSelectedFiles() {
    const container = document.getElementById('selectedList');
    if (!container) return;
    container.innerHTML = '';
    selectedFiles.forEach(function (f, idx) {
        const card = document.createElement('div');
        card.className = 'card file-card';
        card.innerHTML = '<div class="file-info">' +
            '<div class="title"></div><div class="meta">' + humanFileSize(f.size) + '</div></div>' +
            '<button class="btn secondary" title="Remove"><i data-lucide="x"></i></button>';

        card.querySelector('.title').textContent = f.name;
        card.querySelector('button').onclick = function () {
            card.classList.add('card-exit');
            setTimeout(function () { removeSelectedFileAt(idx); }, ANIM_CARD_MS);
        };

        container.appendChild(card);
        requestAnimationFrame(function () { card.classList.add('visible'); });
    });
    try { if (window.lucide?.createIcons) lucide.createIcons(); } catch (e) { }
    updateFileBadge();
}

async function runConvert(file, progressCb) {
    const fs = Module.FS;
    const ext = document.getElementById('formatSelect').value;
    const base = file.name.replace(/\.[^/.]+$/, '') || file.name;
    const outName = base + '.' + ext;
    const root = '/tmp/convert';
    const input = root + '/' + file.name;
    const output = root + '/output';
    const outPath = output + '/' + outName;
    const zip = root + '/archive';
    if (!ext || /[/\\]/.test(file.name) || !/\.[^.]+$/.test(file.name)) {
        return { ok: false, error: 'Invalid filename or format' };
    }
    if (fs.analyzePath(root).exists) return { ok: false, error: 'Converter busy. Please retry.' };
    try {
        progressCb(0.05, 'Reading');
        fs.mkdir(root);
        fs.mkdir(output);
        fs.writeFile(input, new Uint8Array(await file.arrayBuffer()));
        const args = buildConvertArgs(input, outPath);
        for (const [key, value] of Object.entries(window.runtimeOptions || {})) {
            if (value != null && value !== '') args.push('-set', key, String(value));
        }
        progressCb(0.12, 'Running');
        await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
        Module.firstError = '';
        const status = Module.callMain(args);
        if (status || !fs.analyzePath(outPath).exists || !fs.stat(outPath).size) {
            throw new Error(Module.firstError.replaceAll(root + '/', '') || 'Could not convert ' + file.name + ' to .' + ext + '. Check the file and console output.');
        }
        const multiple = fs.readdir(output).length > 3; // Includes . and ..
        if (multiple && !Module.ccall('zip_output', 'number', ['string', 'string'], [output, zip])) {
            throw new Error('Could not package output files');
        }
        const blob = new Blob([fs.readFile(multiple ? zip : outPath)], { type: 'application/octet-stream' });
        log('Finished: ' + file.name);
        return { ok: true, outName: multiple ? base + '.zip' : outName, blobUrl: URL.createObjectURL(blob) };
    } catch (e) {
        log('Conversion error: ' + e);
        return { ok: false, error: e.message || String(e) };
    } finally {
        if (fs.analyzePath(output).exists) {
            for (const name of fs.readdir(output)) {
                if (name !== '.' && name !== '..') fs.unlink(output + '/' + name);
            }
            fs.rmdir(output);
        }
        if (fs.analyzePath(input).exists) fs.unlink(input);
        if (fs.analyzePath(zip).exists) fs.unlink(zip);
        if (fs.analyzePath(root).exists) fs.rmdir(root);
    }
}

async function runAll() {
    if (!selectedFiles.length) { log('No files selected'); return; }

    const runBtn = document.getElementById('runStart');
    const fileInput = document.getElementById('fileInput');
    const pending = document.getElementById('pendingListRight');
    const historyGrid = document.getElementById('historyGrid');

    if (runBtn.disabled) return;
    runBtn.disabled = true;
    document.getElementById('runBack').disabled = true;
    if (fileInput) fileInput.disabled = true;

    for (let i = 0; i < selectedFiles.length; i++) {
        const file = selectedFiles[i];
        const item = document.createElement('div');
        item.className = 'output-item';
        item.innerHTML = '<div class="progress-wrapper"><div class="meta"></div><progress max="1" value="0"></progress></div>';
        const prog = item.querySelector('progress');
        const title = item.querySelector('.meta');
        title.textContent = file.name;
        pending.appendChild(item);

        const res = await runConvert(file, function (p, msg) {
            prog.value = Math.max(0, Math.min(1, p));
            title.textContent = file.name + ' - ' + msg;
        });

        pending.removeChild(item);

        const card = document.createElement('div');
        card.className = 'card';
        const timestamp = new Date().toLocaleString();
        const fmt = document.getElementById('formatSelect').value;

        card.innerHTML = '<div class="title"></div><div class="meta"></div><div class="row"></div><div class="meta timestamp"></div>';
        card.querySelector('.title').textContent = file.name;
        card.querySelector('.timestamp').textContent = timestamp;
        const meta = card.querySelector('.meta');
        const row = card.querySelector('.row');
        if (res.ok) {
            meta.textContent = 'Format: ' + fmt + ' - ' + res.outName;
            row.innerHTML = '<button class="btn secondary"></button><button class="btn secondary btn-spacing">Remove</button>';
            card.dataset.bloburl = res.blobUrl;
            const btns = row.querySelectorAll('button');
            btns[0].textContent = 'Download ' + res.outName;
            btns[0].onclick = function () {
                const a = document.createElement('a');
                a.href = res.blobUrl;
                a.download = res.outName;
                document.body.appendChild(a);
                a.click();
                document.body.removeChild(a);
            };
            btns[1].onclick = function () {
                try { URL.revokeObjectURL(res.blobUrl); } catch (e) { }
                card.classList.add('card-exit');
                setTimeout(function () { card.remove(); updateDownloadsButton(); }, ANIM_CARD_MS);
            };
        } else {
            row.classList.add('error-text');
            row.setAttribute('role', 'alert');
            row.textContent = res.error || 'Conversion failed';
        }

        historyGrid.appendChild(card);
        requestAnimationFrame(function () { card.classList.add('visible'); });
        updateDownloadsButton();
    }

    runBtn.disabled = false;
    document.getElementById('runBack').disabled = false;
    if (fileInput) fileInput.disabled = false;
}

function showStep(id) {
    ['step-files', 'step-format', 'step-run'].forEach(function (s) {
        var el = document.getElementById(s);
        if (!el) return;
        clearTimeout(el.stepTimer);
        el.inert = s !== id;
        if (s === id) {
            el.classList.remove('hidden');
            el.stepTimer = setTimeout(function () { el.classList.add('visible'); }, 10);
        } else {
            el.classList.remove('visible');
            el.stepTimer = setTimeout(function () { el.classList.add('hidden'); }, ANIM_STEP_MS);
        }
    });
    var cb = document.getElementById('toggleConsoleBtn');
    if (cb) cb.style.display = id === 'step-run' ? 'inline-flex' : 'none';
    window.currentStep = id;
}

function setActiveDot(name) {
    ['files', 'format', 'run'].forEach(function (k) {
        var el = document.getElementById('dot-' + k);
        if (el) el.classList.toggle('active', k === name);
    });
}

function navigate(step, dot) {
    showStep(step);
    setActiveDot(dot);
}

function buildUI() {
    var fileInput = document.getElementById('fileInput');
    var dropzone = document.getElementById('dropzone');

    if (fileInput) fileInput.onchange = function (e) { addFilesToSelection(e.target.files); e.target.value = ''; };
    if (dropzone) {
        dropzone.addEventListener('keydown', function (e) {
            if (e.key === 'Enter' || e.key === ' ') {
                e.preventDefault();
                fileInput.click();
            }
        });
        dropzone.addEventListener('click', function () { fileInput.click(); });
        dropzone.addEventListener('dragover', function (e) { e.preventDefault(); dropzone.classList.add('dragover'); });
        dropzone.addEventListener('dragleave', function (e) { e.preventDefault(); dropzone.classList.remove('dragover'); });
        dropzone.addEventListener('drop', function (e) {
            e.preventDefault(); dropzone.classList.remove('dragover');
            addFilesToSelection(e.dataTransfer.files);
        });
    }

    document.getElementById('filesNext')?.addEventListener('click', function () {
        if (selectedFiles.length) {
            navigate('step-format', 'format');
        }
    });
    document.getElementById('formatBack')?.addEventListener('click', function () { navigate('step-files', 'files'); });
    document.getElementById('formatNext')?.addEventListener('click', function () {
        if (document.getElementById('formatSelect').value) navigate('step-run', 'run');
    });
    document.getElementById('runBack')?.addEventListener('click', function () { navigate('step-format', 'format'); });
    document.getElementById('runStart')?.addEventListener('click', runAll);
    document.getElementById('formatSelect')?.addEventListener('change', function (e) { toggleButton('formatNext', !!e.target.value); });

    var consoleBtn = document.getElementById('toggleConsoleBtn');
    if (consoleBtn) {
        consoleBtn.style.display = 'none';
        consoleBtn.addEventListener('click', showConsoleModal);
    }

    document.getElementById('clearDownloadsBtn')?.addEventListener('click', function () {
        var grid = document.getElementById('historyGrid');
        var count = grid?.querySelectorAll('.card').length || 0;
        if (!count) return;
        showConfirmModal('Clear all ' + count + ' downloads?').then(function (ok) {
            if (!ok) return;
            Array.from(grid.querySelectorAll('.card')).forEach(function (c) {
                if (c.dataset.bloburl) try { URL.revokeObjectURL(c.dataset.bloburl); } catch (e) { }
            });
            grid.innerHTML = '';
            updateDownloadsButton();
        });
    });

    try { if (window.lucide?.createIcons) lucide.createIcons(); } catch (e) { }
    initThemeToggle();
    renderSelectedFiles();
    updateDownloadsButton();

    document.addEventListener('keydown', function (e) {
        if (e.key !== 'Enter') return;
        if (e.target !== document.body || document.querySelector('.modal-overlay.open')) return;
        var btnId = { 'step-files': 'filesNext', 'step-format': 'formatNext', 'step-run': 'runStart' }[window.currentStep || 'step-files'];
        var btn = document.getElementById(btnId);
        if (btn && !btn.disabled) { e.preventDefault(); btn.click(); }
    });
}

Module.onRuntimeInitialized = function () {
    buildUI();
    fetchFormats();
    fetchConfig();
    document.getElementById('fileInput').disabled = false;
};
Module.onAbort = function () {
    document.getElementById('dropzoneHint').textContent = 'Converter stopped. Reload the page to try again.';
};
