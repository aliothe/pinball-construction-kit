// Web Audio synthesizer + custom asset player with full iOS Safari / WKWebView safeguards.

const SILENT_WAV_DATA_URI =
    'data:audio/wav;base64,UklGRnQAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YVAAAACAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgA==';

const GESTURE_EVENTS = ['touchstart', 'touchend', 'pointerdown', 'click', 'keydown'];

export class PinballAudio {
    constructor() {
        this.ctx = null;
        this.primed = false;
        this.silentSwitchUnlocked = false;
        this.muted = false;
        this.assetSources = {};
        this.decodedBuffers = new Map();
        this.pendingDecodes = new Set();
        this.destroyed = false;

        this.onGesture = () => {
            this.unlockSynchronously();
        };
        this.onVisibilityChange = () => {
            if (typeof document !== 'undefined' && !document.hidden) {
                if (this.ctx && this.ctx.state !== 'running') {
                    this.primed = false;
                    this.silentSwitchUnlocked = false;
                }
            }
        };

        if (typeof window !== 'undefined') {
            for (const eventName of GESTURE_EVENTS) {
                window.addEventListener(eventName, this.onGesture, { capture: true, passive: true });
            }
        }
        if (typeof document !== 'undefined') {
            document.addEventListener('visibilitychange', this.onVisibilityChange);
        }
    }

    unlockSynchronously() {
        if (this.destroyed || typeof window === 'undefined') {
            return;
        }

        // 1. Bypass iOS physical silent switch (modern iOS 16.4+ + older iOS/WKWebView fallback).
        if (typeof navigator !== 'undefined' && navigator.audioSession) {
            if (navigator.audioSession.type !== 'playback') {
                try {
                    navigator.audioSession.type = 'playback';
                } catch (_err) {
                    // Ignore unsupported audioSession mutation errors.
                }
            }
        } else if (!this.silentSwitchUnlocked && typeof Audio !== 'undefined') {
            this.silentSwitchUnlocked = true;
            try {
                const probe = new Audio(SILENT_WAV_DATA_URI);
                probe.setAttribute('playsinline', '');
                probe.setAttribute('x-webkit-airplay', 'deny');
                const p = probe.play();
                if (p && typeof p.catch === 'function') {
                    p.catch(() => {
                        this.silentSwitchUnlocked = false;
                    });
                }
            } catch (_err) {
                this.silentSwitchUnlocked = false;
            }
        }

        // 2. Create AudioContext synchronously inside user gesture if absent or closed.
        const AudioCtx = window.AudioContext || window.webkitAudioContext;
        if (!AudioCtx) {
            return;
        }
        if (!this.ctx || this.ctx.state === 'closed') {
            this.ctx = new AudioCtx();
            this.primed = false;
        }

        // 3. Always test ctx.state !== 'running' (covers both 'suspended' and iOS 'interrupted').
        if (this.ctx.state !== 'running') {
            try {
                const resumeResult = this.ctx.resume();
                if (resumeResult && typeof resumeResult.catch === 'function') {
                    resumeResult.catch(() => {});
                }
            } catch (_err) {
                // Ignore resume failure outside strict gesture.
            }
        }

        // Play 1-sample silent AudioBufferSourceNode to wake WebKit audio hardware immediately.
        if (!this.primed) {
            try {
                const buffer = this.ctx.createBuffer(1, 1, 22050);
                const src = this.ctx.createBufferSource();
                src.buffer = buffer;
                src.connect(this.ctx.destination);
                src.start(0);
                this.primed = true;
            } catch (_err) {
                // Will retry on next gesture.
            }
        }

        // Trigger deferred decodes now that AudioContext exists.
        this.preloadConfiguredAssets();
    }

    setAudioAssets(audioMap = {}) {
        this.assetSources = audioMap ? { ...audioMap } : {};
        this.decodedBuffers.clear();
        this.pendingDecodes.clear();
        if (this.ctx) {
            this.preloadConfiguredAssets();
        }
    }

    preloadConfiguredAssets() {
        if (!this.ctx || !this.assetSources) {
            return;
        }
        for (const [key, source] of Object.entries(this.assetSources)) {
            if (!source || this.decodedBuffers.has(key) || this.pendingDecodes.has(key)) {
                continue;
            }
            if (typeof AudioBuffer !== 'undefined' && source instanceof AudioBuffer) {
                this.decodedBuffers.set(key, source);
                continue;
            }
            this.decodeAssetEntry(key, source);
        }
    }

    async decodeAssetEntry(key, source) {
        if (!this.ctx || this.destroyed) {
            return;
        }
        this.pendingDecodes.add(key);
        try {
            let arrayBuffer = null;
            if (source instanceof ArrayBuffer) {
                arrayBuffer = source.slice(0);
            } else if (typeof Blob !== 'undefined' && source instanceof Blob) {
                arrayBuffer = await source.arrayBuffer();
            } else if (typeof source === 'string' && typeof fetch === 'function') {
                const resp = await fetch(source);
                if (resp.ok) {
                    arrayBuffer = await resp.arrayBuffer();
                }
            }
            if (arrayBuffer && this.ctx && !this.destroyed) {
                const decoded = await this.ctx.decodeAudioData(arrayBuffer);
                if (!this.destroyed) {
                    this.decodedBuffers.set(key, decoded);
                }
            }
        } catch (_err) {
            // Fall back cleanly to procedural synthesis if a custom asset fails to load/decode.
        } finally {
            this.pendingDecodes.delete(key);
        }
    }

    setMuted(muted) {
        this.muted = Boolean(muted);
    }

    isMuted() {
        return this.muted;
    }

    playCues(cues) {
        if (!Array.isArray(cues)) {
            return;
        }
        for (const cue of cues) {
            this.playCue(cue);
        }
    }

    playCue(cue) {
        if (this.destroyed || this.muted || !cue || !this.ctx || this.ctx.state !== 'running') {
            return;
        }
        const key = String(cue.soundKey || '');
        const volume = Math.max(0, Math.min(1, Number.isFinite(cue.volume) ? cue.volume : 1));
        const pitch = Math.max(0.25, Math.min(4, Number.isFinite(cue.pitch) ? cue.pitch : 1));
        if (volume <= 0) {
            return;
        }

        const customBuffer = this.decodedBuffers.get(key);
        if (customBuffer) {
            const src = this.ctx.createBufferSource();
            src.buffer = customBuffer;
            src.playbackRate.value = pitch;
            const gain = this.ctx.createGain();
            gain.gain.value = volume * 0.7;
            src.connect(gain);
            gain.connect(this.ctx.destination);
            src.start();
            return;
        }

        this.synthesizeCue(key.toLowerCase(), volume, pitch);
    }

    synthesizeCue(key, volume, pitch) {
        const ctx = this.ctx;
        const now = ctx.currentTime;

        const playTone = (type, fStart, fEnd, dur, gainScale) => {
            const osc = ctx.createOscillator();
            const gain = ctx.createGain();
            osc.type = type;
            osc.frequency.setValueAtTime(Math.max(30, fStart * pitch), now);
            if (fEnd !== fStart) {
                osc.frequency.exponentialRampToValueAtTime(Math.max(30, fEnd * pitch), now + dur);
            }
            gain.gain.setValueAtTime(Math.max(0.0001, volume * gainScale), now);
            gain.gain.exponentialRampToValueAtTime(0.0001, now + dur);
            osc.connect(gain);
            gain.connect(ctx.destination);
            osc.start(now);
            osc.stop(now + dur + 0.01);
        };

        if (key.includes('flipper')) {
            playTone('triangle', 170, 75, 0.055, 0.25);
        } else if (key.includes('bumper')) {
            playTone('sine', 340, 120, 0.09, 0.35);
            playTone('square', 680, 260, 0.045, 0.14);
        } else if (key.includes('slingshot') || key.includes('sling')) {
            playTone('sawtooth', 420, 180, 0.075, 0.22);
        } else if (key.includes('drop') || key.includes('bank')) {
            playTone('square', 520, 780, 0.11, 0.18);
        } else if (key.includes('target')) {
            playTone('triangle', 620, 320, 0.06, 0.22);
        } else if (key.includes('rollover')) {
            playTone('sine', 880, 1320, 0.07, 0.18);
        } else if (key.includes('spinner')) {
            playTone('triangle', 1200, 900, 0.025, 0.12);
        } else if (key.includes('saucer')) {
            playTone('sine', 240, 680, 0.16, 0.28);
        } else if (key.includes('launch') || key.includes('plunger')) {
            playTone('sawtooth', 140, 560, 0.14, 0.24);
        } else if (key.includes('drain')) {
            playTone('sawtooth', 260, 75, 0.26, 0.24);
        } else if (key.includes('tilt')) {
            playTone('sawtooth', 110, 82, 0.32, 0.28);
        } else if (key.includes('ball_save') || key.includes('multiball') || key.includes('extra_ball') || key.includes('bonus')) {
            playTone('triangle', 523, 1046, 0.18, 0.24);
        } else if (key.includes('wall')) {
            playTone('sine', 210, 140, 0.03, 0.1);
        } else {
            playTone('sine', 660, 440, 0.05, 0.14);
        }
    }

    destroy() {
        if (this.destroyed) {
            return;
        }
        this.destroyed = true;
        if (typeof window !== 'undefined') {
            for (const eventName of GESTURE_EVENTS) {
                window.removeEventListener(eventName, this.onGesture, { capture: true });
            }
        }
        if (typeof document !== 'undefined') {
            document.removeEventListener('visibilitychange', this.onVisibilityChange);
        }
        this.decodedBuffers.clear();
        this.pendingDecodes.clear();
        if (this.ctx && this.ctx.state !== 'closed') {
            this.ctx.close().catch(() => {});
        }
        this.ctx = null;
    }
}

export function createPinballAudio() {
    return new PinballAudio();
}
