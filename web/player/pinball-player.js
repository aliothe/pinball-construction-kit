// Embeddable pinball player controller for standalone play and Editor live preview.

import { createPinballAudio } from './pinball-audio.js';
import { createPinballInput } from './pinball-input.js';
import { createPinballRenderer } from './pinball-renderer.js';
import { createPinballRenderer25D } from './pinball-renderer-25d.js';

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

function clamp(value, min, max) {
    return value < min ? min : value > max ? max : value;
}

export async function mountPinballPlayer(container, options = {}) {
    if (!container) {
        throw new Error('mountPinballPlayer requires a container element.');
    }

    const showTouchControls = options.showTouchControls !== false;
    const showCameraControls = options.showCameraControls !== false;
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

    // Build cabinet DOM inside container using safe DOM APIs.
    container.replaceChildren();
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

    let cameraBar = null;
    let camCabinetBtn = null;
    let camInspectBtn = null;
    let camTopdownBtn = null;
    let camFlat2dBtn = null;
    let pitchSlider = null;
    let pitchReadout = null;
    let yawSlider = null;
    let yawReadout = null;
    let resetViewBtn = null;

    if (showCameraControls) {
        cameraBar = createElement('div', 'pck-camera-bar');

        const presetsRow = createElement('div', 'pck-camera-presets');
        camCabinetBtn = createElement('button', 'pck-cam-btn', '2.5D Cabinet');
        camCabinetBtn.type = 'button';
        camInspectBtn = createElement('button', 'pck-cam-btn', 'Z-Inspect');
        camInspectBtn.type = 'button';
        camTopdownBtn = createElement('button', 'pck-cam-btn', 'Top-Down');
        camTopdownBtn.type = 'button';
        camFlat2dBtn = createElement('button', 'pck-cam-btn', 'Flat 2D');
        camFlat2dBtn.type = 'button';
        presetsRow.append(camCabinetBtn, camInspectBtn, camTopdownBtn, camFlat2dBtn);

        const slidersRow = createElement('div', 'pck-camera-sliders');

        const pitchGroup = createElement('label', 'pck-slider-group');
        pitchGroup.append(createElement('span', 'pck-slider-label', 'Tilt'));
        pitchSlider = createElement('input', 'pck-slider');
        pitchSlider.type = 'range';
        pitchSlider.min = '0';
        pitchSlider.max = '60';
        pitchSlider.step = '1';
        pitchSlider.value = '48';
        pitchReadout = createElement('span', 'pck-slider-value', '48°');
        pitchGroup.append(pitchSlider, pitchReadout);

        const yawGroup = createElement('label', 'pck-slider-group');
        yawGroup.append(createElement('span', 'pck-slider-label', 'Angle'));
        yawSlider = createElement('input', 'pck-slider');
        yawSlider.type = 'range';
        yawSlider.min = '-35';
        yawSlider.max = '35';
        yawSlider.step = '1';
        yawSlider.value = '0';
        yawReadout = createElement('span', 'pck-slider-value', '0°');
        yawGroup.append(yawSlider, yawReadout);

        resetViewBtn = createElement('button', 'pck-cam-btn pck-cam-reset', 'Reset View');
        resetViewBtn.type = 'button';

        slidersRow.append(pitchGroup, yawGroup, resetViewBtn);
        cameraBar.append(presetsRow, slidersRow);
    }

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

    root.append(hudBar, badgesBar);
    if (cameraBar) {
        root.append(cameraBar);
    }
    root.append(stage, controlsBar);
    if (touchBar) {
        root.append(touchBar);
    }
    container.append(root);

    let rendererMode = options.rendererMode === '2d' ? '2d' : '25d';
    let currentCameraMode =
        options.cameraMode === 'inspect' || options.cameraMode === 'topdown' ? options.cameraMode : 'cabinet';
    let currentTableDef = null;
    let currentAssets = {};

    function createActiveRenderer(mode) {
        const instance = mode === '2d' ? createPinballRenderer(canvas) : createPinballRenderer25D(canvas);
        if (mode === '25d' && typeof instance.setCameraMode === 'function') {
            instance.setCameraMode(currentCameraMode);
        }
        return instance;
    }

    let renderer = createActiveRenderer(rendererMode);
    const audio = createPinballAudio();
    const input = createPinballInput(canvas);

    let paused = false;
    let destroyed = false;
    let rafId = 0;
    let lastTimeMs = 0;
    let lastSnapshot = null;
    let prevLeftFlipper = false;
    let prevRightFlipper = false;
    let dragState = null;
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

    function getCameraPose() {
        if (rendererMode === '25d' && typeof renderer.getCameraPose === 'function') {
            return renderer.getCameraPose();
        }
        const pfW = currentTableDef?.playfield?.width || 400;
        const pfH = currentTableDef?.playfield?.height || 800;
        return {
            mode: 'topdown',
            pitchDeg: 0,
            yawDeg: 0,
            distance: 920,
            targetX: pfW * 0.5,
            targetY: pfH * 0.5,
            targetZ: 0,
            fovDeg: 42,
        };
    }

    function syncCameraUi() {
        const inspectActive = rendererMode === '25d' && currentCameraMode === 'inspect';
        canvas.classList.toggle('pck-canvas-inspect', inspectActive);
        canvas.classList.toggle('pck-canvas-grabbing', inspectActive && Boolean(dragState));

        if (!showCameraControls) {
            return;
        }
        const activeMode = rendererMode === '2d' ? '2d' : currentCameraMode;
        camCabinetBtn.classList.toggle('pck-cam-btn-active', activeMode === 'cabinet');
        camInspectBtn.classList.toggle('pck-cam-btn-active', activeMode === 'inspect');
        camTopdownBtn.classList.toggle('pck-cam-btn-active', activeMode === 'topdown');
        camFlat2dBtn.classList.toggle('pck-cam-btn-active', activeMode === '2d');

        const pose = getCameraPose();
        const clampedPitch = Math.round(clamp(pose.pitchDeg ?? 0, 0, 60));
        const clampedYaw = Math.round(clamp(pose.yawDeg ?? 0, -35, 35));
        pitchSlider.value = String(clampedPitch);
        pitchReadout.textContent = `${clampedPitch}°`;
        yawSlider.value = String(clampedYaw);
        yawReadout.textContent = `${clampedYaw}°`;
    }

    function renderImmediate() {
        if (lastSnapshot && renderer) {
            renderer.render(lastSnapshot, 0);
        }
    }

    function setRendererMode(mode) {
        const nextMode = mode === '2d' ? '2d' : '25d';
        if (nextMode !== rendererMode) {
            dragState = null;
            renderer.destroy();
            rendererMode = nextMode;
            renderer = createActiveRenderer(rendererMode);
            if (currentTableDef) {
                renderer.setTable(currentTableDef, currentAssets);
            }
            renderer.resize();
            renderImmediate();
        }
        syncCameraUi();
    }

    function getRendererMode() {
        return rendererMode;
    }

    function setCameraMode(mode) {
        const validMode = mode === 'inspect' || mode === 'topdown' ? mode : 'cabinet';
        currentCameraMode = validMode;
        dragState = null;
        if (rendererMode !== '25d') {
            setRendererMode('25d');
            return;
        }
        if (typeof renderer.setCameraMode === 'function') {
            renderer.setCameraMode(validMode);
        }
        syncCameraUi();
        renderImmediate();
    }

    function getCameraMode() {
        if (rendererMode === '25d' && typeof renderer.getCameraMode === 'function') {
            return renderer.getCameraMode();
        }
        return currentCameraMode;
    }

    function setCameraPose(partialPose) {
        if (!partialPose || typeof partialPose !== 'object') {
            return;
        }
        if (rendererMode !== '25d') {
            currentCameraMode = 'inspect';
            setRendererMode('25d');
        }
        if (typeof renderer.setCameraPose === 'function') {
            renderer.setCameraPose(partialPose);
        }
        syncCameraUi();
        renderImmediate();
    }

    function resetCamera() {
        dragState = null;
        if (rendererMode === '25d' && typeof renderer.resetCamera === 'function') {
            renderer.resetCamera();
        }
        syncCameraUi();
        renderImmediate();
    }

    function screenToPlayfield(clientX, clientY, targetZ = 0) {
        if (rendererMode === '25d' && typeof renderer.screenToPlayfield === 'function') {
            return renderer.screenToPlayfield(clientX, clientY, targetZ);
        }
        const rect = canvas.getBoundingClientRect();
        if (!rect.width || !rect.height || !currentTableDef?.playfield) {
            return null;
        }
        const pfW = Math.max(1, currentTableDef.playfield.width);
        const pfH = Math.max(1, currentTableDef.playfield.height);
        const pad = 12;
        const availW = Math.max(1, rect.width - pad * 2);
        const availH = Math.max(1, rect.height - pad * 2);
        const scale = Math.min(availW / pfW, availH / pfH);
        const originX = (rect.width - pfW * scale) * 0.5;
        const originY = (rect.height - pfH * scale) * 0.5;
        return {
            x: (clientX - rect.left - originX) / scale,
            y: (clientY - rect.top - originY) / scale,
            z: targetZ,
        };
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

    if (showCameraControls) {
        listen(camCabinetBtn, 'click', () => setCameraMode('cabinet'));
        listen(camInspectBtn, 'click', () => setCameraMode('inspect'));
        listen(camTopdownBtn, 'click', () => setCameraMode('topdown'));
        listen(camFlat2dBtn, 'click', () => setRendererMode('2d'));
        listen(resetViewBtn, 'click', () => resetCamera());

        listen(pitchSlider, 'input', () => {
            const pitchDeg = Number(pitchSlider.value);
            if (rendererMode !== '25d') {
                currentCameraMode = 'inspect';
                setRendererMode('25d');
            }
            setCameraPose({ pitchDeg });
        });

        listen(yawSlider, 'input', () => {
            const yawDeg = Number(yawSlider.value);
            if (rendererMode !== '25d') {
                currentCameraMode = 'inspect';
                setRendererMode('25d');
            }
            setCameraPose({ yawDeg });
        });
    }

    // Z-Inspect interactive mouse/pointer orbit, pan, and wheel zoom (captures before PinballInput).
    listen(
        stage,
        'pointerdown',
        (event) => {
            if (destroyed || event.target !== canvas) {
                return;
            }
            if (rendererMode !== '25d' || currentCameraMode !== 'inspect') {
                return;
            }
            event.stopPropagation();
            event.preventDefault();
            dragState = {
                pointerId: event.pointerId,
                button: event.button,
                shiftKey: event.shiftKey,
                lastX: event.clientX,
                lastY: event.clientY,
            };
            try {
                canvas.setPointerCapture(event.pointerId);
            } catch (_err) {
                // Ignore unsupported pointer capture errors.
            }
            syncCameraUi();
        },
        { capture: true }
    );

    if (typeof window !== 'undefined') {
        listen(window, 'pointermove', (event) => {
            if (destroyed || !dragState || event.pointerId !== dragState.pointerId) {
                return;
            }
            const dx = event.clientX - dragState.lastX;
            const dy = event.clientY - dragState.lastY;
            dragState.lastX = event.clientX;
            dragState.lastY = event.clientY;

            const pose = getCameraPose();
            const panRequested = dragState.button === 2 || (event.buttons & 2) !== 0 || dragState.shiftKey || event.shiftKey;
            if (panRequested) {
                const pfW = currentTableDef?.playfield?.width || 400;
                const pfH = currentTableDef?.playfield?.height || 800;
                const panScale = (pose.distance || 920) / Math.max(200, canvas.clientHeight || 600);
                const yawRad = ((pose.yawDeg || 0) * Math.PI) / 180;
                const worldDx = (dx * Math.cos(yawRad) + dy * Math.sin(yawRad)) * panScale;
                const worldDy = (-dx * Math.sin(yawRad) + dy * Math.cos(yawRad)) * panScale;
                setCameraPose({
                    targetX: clamp((pose.targetX ?? pfW * 0.5) - worldDx, -160, pfW + 160),
                    targetY: clamp((pose.targetY ?? pfH * 0.5) - worldDy, -160, pfH + 160),
                });
            } else {
                setCameraPose({
                    yawDeg: clamp((pose.yawDeg ?? 0) + dx * 0.28, -40, 40),
                    pitchDeg: clamp((pose.pitchDeg ?? 0) + dy * 0.25, 0, 62),
                });
            }
        });

        const endCameraDrag = (event) => {
            if (!dragState || event.pointerId !== dragState.pointerId) {
                return;
            }
            dragState = null;
            try {
                if (canvas.hasPointerCapture && canvas.hasPointerCapture(event.pointerId)) {
                    canvas.releasePointerCapture(event.pointerId);
                }
            } catch (_err) {
                // Ignore unsupported pointer capture errors.
            }
            syncCameraUi();
        };

        listen(window, 'pointerup', endCameraDrag);
        listen(window, 'pointercancel', endCameraDrag);
    }

    listen(canvas, 'contextmenu', (event) => {
        if (rendererMode === '25d' && currentCameraMode === 'inspect') {
            event.preventDefault();
        }
    });

    listen(
        canvas,
        'wheel',
        (event) => {
            if (destroyed || rendererMode !== '25d' || currentCameraMode !== 'inspect') {
                return;
            }
            event.preventDefault();
            const pose = getCameraPose();
            setCameraPose({
                distance: clamp((pose.distance || 920) + event.deltaY * 0.75, 420, 1800),
            });
        },
        { passive: false }
    );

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
                renderImmediate();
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
        currentTableDef = tableObj;
        currentAssets = assets || {};
        renderer.setTable(currentTableDef, currentAssets);
        audio.setAudioAssets(currentAssets?.audio || {});
        prevLeftFlipper = false;
        prevRightFlipper = false;
        lastSnapshot = runtime.getRenderSnapshot();
        syncCameraUi();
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

    syncCameraUi();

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
        dragState = null;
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
        container.replaceChildren();
    }

    return {
        loadTable,
        startGame,
        resetGame,
        pause,
        resume,
        setMuted,
        getSnapshot,
        setCameraMode,
        getCameraMode,
        setCameraPose,
        getCameraPose,
        resetCamera,
        setRendererMode,
        getRendererMode,
        screenToPlayfield,
        destroy,
    };
}
