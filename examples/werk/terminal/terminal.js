// SPDX-License-Identifier: MIT
// Runs with the three bundled UMDs in a private WKContentWorld. `settings`
// is a structured argument from WebKit, not a string interpolated into JS.
(() => {
    'use strict';
    const screen = document.getElementById('screen');
    const send = message => window.webkit.messageHandlers.werkTerminal.postMessage(message);
    const term = new Terminal({
        fontFamily: '"SF Mono", Menlo, Monaco, monospace', fontSize: 13, lineHeight: 1.2,
        scrollback: 10000, logLevel: 'off', allowProposedApi: true,
        linkHandler: { activate() {} }, // No navigation, including OSC 8 links.
    });
    const fit = new FitAddon.FitAddon();
    const search = new SearchAddon.SearchAddon();
    term.loadAddon(fit);
    term.loadAddon(search);
    term.parser.registerOscHandler(52, () => true); // No programmatic clipboard.

    function appearance({ foreground, background, dark, blink, fontFamily, fontSize }) {
        document.documentElement.style.colorScheme = dark ? 'dark' : 'light';
        document.documentElement.style.background = document.body.style.background = background;
        term.options.cursorBlink = blink;
        if (fontFamily) term.options.fontFamily = `${JSON.stringify(fontFamily)}, Menlo, monospace`;
        if (fontSize) term.options.fontSize = fontSize;
        if (term.element) requestAnimationFrame(resize);
        term.options.theme = {
            foreground, background, cursor: foreground, cursorAccent: background,
            selectionBackground: foreground + '42', selectionInactiveBackground: foreground + '2a',
            ...(dark ? {
                black: '#55565f', red: '#ff828f', green: '#88d8a0', yellow: '#edca80',
                blue: '#8db9ff', magenta: '#d7a3ff', cyan: '#74d4d3', white: '#dedee5',
                brightBlack: '#92949e', brightRed: '#ffa1ab', brightGreen: '#a2eabe', brightYellow: '#ffe09c',
                brightBlue: '#adcdff', brightMagenta: '#e5bfff', brightCyan: '#9cecec', brightWhite: '#ffffff',
            } : {
                black: '#18181b', red: '#b42339', green: '#147342', yellow: '#8d5503',
                blue: '#2355af', magenta: '#8638a5', cyan: '#016779', white: '#707078',
                brightBlack: '#63636d', brightRed: '#d02147', brightGreen: '#12824a', brightYellow: '#a5690b',
                brightBlue: '#1963cc', brightMagenta: '#9c3dc4', brightCyan: '#077e90', brightWhite: '#929299',
            }),
        };
    }
    appearance(settings);
    term.open(screen);
    term.textarea.spellcheck = false;
    term.textarea.setAttribute('autocorrect', 'off');
    term.textarea.setAttribute('autocapitalize', 'off');

    // Xterm owns keyboard encoding (including Ctrl-C, arrows, IME and modes).
    // No command submission endpoint. Plain-text paste never supplies Return,
    // escape sequences, or a bracketed-paste terminator from the clipboard.
    function paste(text) {
        const plain = text.replace(/[\x00-\x1f\x7f-\x9f\u2028\u2029]+/g, ' ');
        if (plain && plain.length <= 1024 * 1024) term.paste(plain);
    }
    document.addEventListener('paste', event => {
        event.preventDefault();
        event.stopImmediatePropagation();
        if (event.isTrusted) paste(event.clipboardData.getData('text/plain'));
    }, true);
    for (const type of ['dragover', 'drop', 'dragstart', 'contextmenu']) {
        document.addEventListener(type, event => event.preventDefault(), true);
    }
    term.onData(data => send({ type: 'input', data }));
    term.onBinary(data => send({ type: 'binary', data }));
    term.attachCustomKeyEventHandler(event => {
        if (!event.metaKey || event.altKey || event.ctrlKey) return true;
        const key = event.key.toLowerCase();
        if (key !== 'f' && key !== 'k') return true;
        event.preventDefault();
        if (event.type === 'keydown' && event.isTrusted) {
            if (key === 'f') send({ type: 'find' });
            else clear();
        }
        return false;
    });

    search.onDidChangeResults(({ resultIndex, resultCount }) => {
        send({ type: 'matches', index: resultIndex + 1, count: resultCount });
    });
    function find(query, direction) {
        if (!query) {
            search.clearDecorations();
            term.clearSelection();
            send({ type: 'matches', index: 0, count: 0 });
            return;
        }
        const options = {
            incremental: direction === 0,
            decorations: {
                matchBorder: '#bd8739', matchOverviewRuler: '#bd8739',
                activeMatchBorder: '#ff6187', activeMatchColorOverviewRuler: '#ff6187',
            },
        };
        if (direction < 0) search.findPrevious(query, options);
        else search.findNext(query, options);
    }
    function clear() {
        find('', 0);
        term.clear(); // Preserve the prompt; do not send a command to the PTY.
        term.scrollToBottom();
    }
    let columns = 0, rows = 0;
    function resize() {
        if (screen.clientWidth < 32 || screen.clientHeight < 16) return;
        if (!fit.proposeDimensions()) return;
        fit.fit();
        if (term.cols === columns && term.rows === rows) return;
        columns = term.cols;
        rows = term.rows;
        send({ type: 'size', columns, rows });
    }
    globalThis.WerkTerminal = Object.freeze({
        appearance, paste, find, clear, resize,
        selection: () => term.getSelection(),
        selectAll: () => term.selectAll(),
        focus: () => term.focus(),
        ended: () => { term.options.disableStdin = true; term.options.cursorBlink = false; },
        write: chunk => new Promise(done => {
            // Keep UTF-8 byte boundaries and split control sequences intact.
            const data = Uint8Array.from(atob(chunk), c => c.charCodeAt(0));
            term.write(data, () => done(null));
        }),
    });
    new ResizeObserver(resize).observe(screen);
    resize();
})();
