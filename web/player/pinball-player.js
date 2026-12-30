// Embeddable pinball player controller for standalone play and Editor live preview.

import { createPinballAudio } from './pinball-audio.js';
import { createPinballInput } from './pinball-input.js';
import { createPinballRenderer } from './pinball-renderer.js';

function createElement(tag, className, text = '') {
    const el = document.createElement(tag);
    if (className) {
        el.className = className;
    }
    if (text) {
        el.textContent = text;
    }
    return el;
}

function formatScore(value) {
    return Number(value || 0).toLocaleString('en-US');
}

export async function mountPinballPlayer(container, options = {}) {
    if (!container) {
        throw new Error('mountPinballPlayer requires a container element.');
    }

    const showTouchControls = options.showTouchControls !== false;
    const onHudUpdate = typeof options.onHudUpdate === 'function' ? options.onHudUpdate : null;
    const onError = typeof options.onError === 'function' ? options.onError : null;

    let runtime = options.runtime || null;
    let ownsRuntime = false;
    if (!runtime) {
        const loader = await import('../engine-loader.js');
        runtime = await loader.createPinballRuntime({
            wasmModuleUrl: options.wasmModuleUrl,
        });
        ownsRuntime = true;
    }

    // Build cabinet DOM inside container.
    container.innerHTML = '';
    const root = createElement('div', 'pck-player-root');

    const hudBar = createElement('div', 'pck-hud-bar');
    const scoreBlock = createElement('div', 'pck-hud-cell');
    scoreBlock.append(createElement('span', 'pck-hud-label', 'SCORE'));
    const scoreVal = createElement('span', 'pck-hud-value pck-hud-score', '0');
    scoreBlock.append(scoreVal);

    const highBlock = createElement('div', 'pck-hud-cell');
    highBlock.append(createElement('span', 'pck-hud-label', 'HIGH'));
    const highVal = createElement('span', 'pck-hud-value', '0');
    highBlock.append(highVal);

    const ballBlock = createElement('div', 'pck-hud-cell');
    ballBlock.append(createElement('span', 'pck-hud-label', 'BALL'));
    const ballVal = createElement('span', 'pck-hud-value', '0 / 3');
    ballBlock.append(ballVal);

    const multBlock = createElement('div', 'pck-hud-cell');
    multBlock.append(createElement('span', 'pck-hud-label', 'MULT'));
    const multVal = createElement('span', 'pck-hud-value pck-hud-accent', 'x1');
    multBlock.append(multVal);

    hudBar.append(scoreBlock, highBlock, ballBlock, multBlock);

    const badgesBar = createElement('div', 'pck-badges-bar');
    const phaseBadge = createElement('span', 'pck-badge pck-badge-phase', 'ATTRACT');
    const ballSaveBadge = createElement('span', 'pck-badge pck-badge-save pck-hidden', 'BALL SAVE');
    const tiltBadge = createElement('span', 'pck-badge pck-badge-tilt pck-hidden', 'TILT');
    const statusBanner = createElement('span', 'pck-status-banner', 'PRESS START');
    badgesBar.append(phaseBadge, ballSaveBadge, tiltBadge, statusBanner);

    const stage = createElement('div', 'pck-stage');
    const canvas = createElement('canvas', 'pck-canvas');
    const errorOverlay = createElement('div', 'pck-error-overlay pck-hidden');
    stage.append(canvas, errorOverlay);

    const controlsBar = createElement('div', 'pck-controls-bar');
    const startBtn = createElement('button', 'pck-btn pck-btn-primary', 'Start');
    startBtn.type = 'button';
    const resetBtn = createElement('button', 'pck-btn', 'Reset');
    resetBtn.type = 'button';
    const pauseBtn = createElement('button', 'pck-btn', 'Pause');
    pauseBtn.type = 'button';
    const muteBtn = createElement('button', 'pck-btn', 'Mute');
    muteBtn.type = 'button';
    controlsBar.append(startBtn, resetBtn, pauseBtn, muteBtn);

    let touchBar = null;
    let leftFlipperBtn = null;
    let nudgeLeftBtn = null;
    let nudgeUpBtn = null;
    let plungerBtn = null;
    let nudgeRightBtn = null;
    let rightFlipperBtn = null;

    if (showTouchControls) {
        touchBar = createElement('div', 'pck-touch-bar');
        leftFlipperBtn = createElement('button', 'pck-touch-btn pck-touch-flipper', 'L FLIP');
        leftFlipperBtn.type = 'button';
        nudgeLeftBtn = createElement('button', 'pck-touch-btn pck-touch-nudge', '◀');
        nudgeLeftBtn.type = 'button';
        nudgeLeftBtn.title = 'Nudge Left (X)';
        nudgeUpBtn = createElement('button', 'pck-touch-btn pck-touch-nudge', '▲');
        nudgeUpBtn.type = 'button';
        nudgeUpBtn.title = 'Nudge Up (ArrowUp)';
        plungerBtn = createElement('button', 'pck-touch-btn pck-touch-plunger', 'LAUNCH');
        plungerBtn.type = 'button';
        nudgeRightBtn = createElement('button', 'pck-touch-btn pck-touch-nudge', '▶');
        nudgeRightBtn.type = 'button';
        nudgeRightBtn.title = 'Nudge Right (.)';
        rightFlipperBtn = createElement('button', 'pck-touch-btn pck-touch-flipper', 'R FLIP');
        rightFlipperBtn.type = 'button';
        touchBar.append(leftFlipperBtn, nudgeLeftBtn, nudgeUpBtn, plungerBtn, nudgeRightBtn, rightFlipperBtn);
    }

    root.append(hudBar, badgesBar, stage, controlsBar);
    if (touchBar) {
        root.append(touchBar);
    }
    container.append(root);

    const renderer = createPinballRenderer(canvas);
    const audio = createPinballAudio();
    const input = createPinballInput(canvas);

    let paused = false;
    let destroyed = false;
    let rafId = 0;
    let lastTimeMs = 0;
    let lastSnapshot = null;
    let prevLeftFlipper = false;
    let prevRightFlipper = false;
    const listenerCleanups = [];

    function listen(target, type, handler, opts) {
        if (!target) {
            return;
        }
        target.addEventListener(type, handler, opts);
        listenerCleanups.push(() => target.removeEventListener(type, handler, opts));
    }

    function showError(message) {
        errorOverlay.textContent = message;
        errorOverlay.classList.remove('pck-hidden');
        if (onError) {
            onError(message);
        }
    }

    function clearError() {
        errorOverlay.textContent = '';
        errorOverlay.classList.add('pck-hidden');
    }

    function updateHudDom(snapshot) {
        const hud = snapshot?.hud;
        if (!hud) {
            return;
        }
        scoreVal.textContent = formatScore(hud.score);
        highVal.textContent = formatScore(hud.highScore);
        ballVal.textContent = `${hud.ballNumber} / ${hud.totalBalls || 3}`;
        multVal.textContent = `x${hud.multiplier || 1}`;
        phaseBadge.textContent = String(hud.phase || 'Attract').toUpperCase();

        if (hud.ballSaveActive) {
            ballSaveBadge.textContent = `SAVE ${Math.ceil(hud.ballSaveRemainingSeconds)}s`;
            ballSaveBadge.classList.remove('pck-hidden');
        } else {
            ballSaveBadge.classList.add('pck-hidden');
        }

        if (hud.tilted) {
            tiltBadge.textContent = 'TILT!';
            tiltBadge.classList.remove('pck-hidden');
        } else if (hud.tiltWarnings > 0) {
            tiltBadge.textContent = `WARN ${hud.tiltWarnings}`;
            tiltBadge.classList.remove('pck-hidden');
        } else {
            tiltBadge.classList.add('pck-hidden');
        }

        statusBanner.textContent = hud.statusBanner || (paused ? 'PAUSED' : '');
        if (onHudUpdate) {
            onHudUpdate(hud, snapshot);
        }
    }

    function bindHoldButton(btn, onDown, onUp) {
        listen(btn, 'pointerdown', (e) => {
            e.preventDefault();
            audio.unlockSynchronously();
            onDown();
        });
        listen(btn, 'pointerup', () => onUp());
        listen(btn, 'pointercancel', () => onUp());
        listen(btn, 'pointerleave', () => onUp());
    }

    listen(startBtn, 'click', () => {
        audio.unlockSynchronously();
        startGame();
    });
    listen(resetBtn, 'click', () => {
        audio.unlockSynchronously();
        resetGame();
    });
    listen(pauseBtn, 'click', () => {
        if (paused) {
            resume();
        } else {
            pause();
        }
    });
    listen(muteBtn, 'click', () => {
        audio.unlockSynchronously();
        setMuted(!audio.isMuted());
    });

    if (showTouchControls) {
        bindHoldButton(
            leftFlipperBtn,
            () => input.setVirtualFlipper('left', true),
            () => input.setVirtualFlipper('left', false)
        );
        bindHoldButton(
            rightFlipperBtn,
            () => input.setVirtualFlipper('right', true),
            () => input.setVirtualFlipper('right', false)
        );
        bindHoldButton(
            plungerBtn,
            () => input.setVirtualPlungerHeld(true),
            () => input.setVirtualPlungerHeld(false)
        );
        listen(nudgeLeftBtn, 'click', () => {
            audio.unlockSynchronously();
            input.triggerVirtualNudge('left');
        });
        listen(nudgeUpBtn, 'click', () => {
            audio.unlockSynchronously();
            input.triggerVirtualNudge('up');
        });
        listen(nudgeRightBtn, 'click', () => {
            audio.unlockSynchronously();
            input.triggerVirtualNudge('right');
        });
    }

    let resizeObserver = null;
    if (typeof ResizeObserver !== 'undefined') {
        resizeObserver = new ResizeObserver(() => {
            if (!destroyed) {
                renderer.resize();
                if (lastSnapshot) {
                    renderer.render(lastSnapshot, 0);
                }
            }
        });
        resizeObserver.observe(stage);
    }

    function loadTable(tableJsonOrDef, assets = {}) {
        let jsonStr = '';
        let tableObj = null;
        try {
            if (typeof tableJsonOrDef === 'string') {
                jsonStr = tableJsonOrDef;
                tableObj = JSON.parse(tableJsonOrDef);
            } else if (tableJsonOrDef && typeof tableJsonOrDef === 'object') {
                tableObj = tableJsonOrDef;
                jsonStr = JSON.stringify(tableJsonOrDef);
            } else {
                throw new Error('Table definition must be a JSON string or object.');
            }
        } catch (err) {
            const msg = err?.message || 'Invalid JSON table payload.';
            showError(msg);
            return { ok: false, error: msg };
        }

        const result = runtime.loadTableJson(jsonStr);
        if (!result || !result.ok) {
            const msg = result?.error || 'Failed to load table definition.';
            showError(msg);
            return { ok: false, error: msg };
        }

        clearError();
        renderer.setTable(tableObj, assets);
        audio.setAudioAssets(assets?.audio || {});
        prevLeftFlipper = false;
        prevRightFlipper = false;
        lastSnapshot = runtime.getRenderSnapshot();
        renderer.render(lastSnapshot, 0);
        updateHudDom(lastSnapshot);
        return { ok: true };
    }

    function startGame() {
        runtime.startGame();
        paused = false;
        pauseBtn.textContent = 'Pause';
        lastSnapshot = runtime.getRenderSnapshot();
        renderer.render(lastSnapshot, 0);
        updateHudDom(lastSnapshot);
    }

    function resetGame() {
        runtime.resetGame();
        paused = false;
        pauseBtn.textContent = 'Pause';
        lastSnapshot = runtime.getRenderSnapshot();
        renderer.render(lastSnapshot, 0);
        updateHudDom(lastSnapshot);
    }

    function pause() {
        paused = true;
        pauseBtn.textContent = 'Resume';
        if (lastSnapshot) {
            updateHudDom(lastSnapshot);
        }
    }

    function resume() {
        paused = false;
        pauseBtn.textContent = 'Pause';
        lastTimeMs = 0;
        if (lastSnapshot) {
            updateHudDom(lastSnapshot);
        }
    }

    function setMuted(muted) {
        audio.setMuted(muted);
        muteBtn.textContent = audio.isMuted() ? 'Unmute' : 'Mute';
    }

    function getSnapshot() {
        return lastSnapshot || runtime.getRenderSnapshot();
    }

    function tick(nowMs) {
        if (destroyed) {
            return;
        }
        const dt = lastTimeMs > 0 ? Math.min(0.05, Math.max(0, (nowMs - lastTimeMs) / 1000)) : 1 / 60;
        lastTimeMs = nowMs;

        if (!paused && renderer.table) {
            const sampled = input.sampleInput(dt);
            if (sampled.nudgeLeft || sampled.nudgeRight || sampled.nudgeUp) {
                renderer.triggerShake(4.5, 0.14);
            }
            runtime.setInput(sampled);
            runtime.step(dt);

            const snapshot = runtime.getRenderSnapshot();
            lastSnapshot = snapshot;

            const cues = runtime.drainAudioCues();
            const flippersActive =
                !snapshot.hud?.tilted &&
                (snapshot.hud?.phase === 'ReadyToLaunch' || snapshot.hud?.phase === 'BallInPlay');
            if (flippersActive) {
                if (sampled.leftFlipperHeld && !prevLeftFlipper) {
                    audio.playCue({ soundKey: 'flipper_up', volume: 0.45, pitch: 1.0 });
                }
                if (sampled.rightFlipperHeld && !prevRightFlipper) {
                    audio.playCue({ soundKey: 'flipper_up', volume: 0.45, pitch: 1.06 });
                }
            }
            prevLeftFlipper = sampled.leftFlipperHeld;
            prevRightFlipper = sampled.rightFlipperHeld;

            audio.playCues(cues);
            renderer.render(snapshot, dt);
            updateHudDom(snapshot);
        } else if (lastSnapshot) {
            renderer.render(lastSnapshot, 0);
        }

        rafId = window.requestAnimationFrame(tick);
    }

    if (options.tableJson) {
        const res = loadTable(options.tableJson, options.assets || {});
        if (res.ok && options.autoStart) {
            startGame();
        }
    }

    rafId = window.requestAnimationFrame(tick);

    function destroy() {
        if (destroyed) {
            return;
        }
        destroyed = true;
        if (rafId) {
            window.cancelAnimationFrame(rafId);
            rafId = 0;
        }
        if (resizeObserver) {
            resizeObserver.disconnect();
            resizeObserver = null;
        }
        for (const cleanup of listenerCleanups) {
            cleanup();
        }
        listenerCleanups.length = 0;
        input.destroy();
        audio.destroy();
        renderer.destroy();
        if (ownsRuntime && runtime && typeof runtime.destroy === 'function') {
            runtime.destroy();
        }
        container.innerHTML = '';
    }

    return {
        loadTable,
        startGame,
        resetGame,
        pause,
        resume,
        setMuted,
        getSnapshot,
        destroy,
    };
}
