// Keyboard, mouse, and multi-touch input controller for the Pinball Construction Kit player.

const LEFT_FLIPPER_CODES = new Set(['KeyZ', 'ShiftLeft', 'ArrowLeft']);
const RIGHT_FLIPPER_CODES = new Set(['Slash', 'ShiftRight', 'ArrowRight']);
const PLUNGER_CODES = new Set(['Space', 'ArrowDown']);

function isEditableTarget(target) {
    if (!target || typeof target !== 'object') {
        return false;
    }
    const tag = target.tagName ? String(target.tagName).toUpperCase() : '';
    return tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || Boolean(target.isContentEditable);
}

export class PinballInput {
    constructor(canvas, options = {}) {
        this.canvas = canvas || null;
        this.onAction = typeof options.onAction === 'function' ? options.onAction : null;
        this.destroyed = false;

        this.leftKeys = new Set();
        this.rightKeys = new Set();
        this.plungerKeys = new Set();
        this.touchLeftPointers = new Set();
        this.touchRightPointers = new Set();
        this.virtualLeftFlipper = false;
        this.virtualRightFlipper = false;
        this.virtualPlungerHeld = false;
        this.virtualPlungerPull = null;

        this.plungerPull = 0;
        this.pendingPlungerRelease = false;
        this.pendingNudgeLeft = false;
        this.pendingNudgeRight = false;
        this.pendingNudgeUp = false;
        this.pendingStart = false;
        this.pendingRestart = false;

        this.onKeyDown = (event) => {
            if (this.destroyed || isEditableTarget(event.target)) {
                return;
            }
            const code = event.code;
            let handled = false;
            if (LEFT_FLIPPER_CODES.has(code)) {
                this.leftKeys.add(code);
                handled = true;
            } else if (RIGHT_FLIPPER_CODES.has(code)) {
                this.rightKeys.add(code);
                handled = true;
            } else if (PLUNGER_CODES.has(code)) {
                this.plungerKeys.add(code);
                handled = true;
            } else if (code === 'KeyX' && !event.repeat) {
                this.pendingNudgeLeft = true;
                handled = true;
            } else if (code === 'Period' && !event.repeat) {
                this.pendingNudgeRight = true;
                handled = true;
            } else if (code === 'ArrowUp' && !event.repeat) {
                this.pendingNudgeUp = true;
                handled = true;
            } else if (code === 'Enter' && !event.repeat) {
                this.pendingStart = true;
                handled = true;
            } else if (code === 'KeyR' && !event.repeat) {
                this.pendingRestart = true;
                handled = true;
            }

            if (handled) {
                event.preventDefault();
            }
        };

        this.onKeyUp = (event) => {
            if (this.destroyed) {
                return;
            }
            const code = event.code;
            if (LEFT_FLIPPER_CODES.has(code)) {
                this.leftKeys.delete(code);
            } else if (RIGHT_FLIPPER_CODES.has(code)) {
                this.rightKeys.delete(code);
            } else if (PLUNGER_CODES.has(code)) {
                const wasHeld = this.plungerKeys.has(code);
                this.plungerKeys.delete(code);
                if (wasHeld && this.plungerKeys.size === 0 && !this.virtualPlungerHeld && this.plungerPull > 0.01) {
                    this.pendingPlungerRelease = true;
                }
            }
        };

        this.onWindowBlur = () => {
            this.leftKeys.clear();
            this.rightKeys.clear();
            this.plungerKeys.clear();
            this.touchLeftPointers.clear();
            this.touchRightPointers.clear();
            this.virtualLeftFlipper = false;
            this.virtualRightFlipper = false;
            this.virtualPlungerHeld = false;
        };

        this.onPointerDown = (event) => {
            if (this.destroyed || !this.canvas) {
                return;
            }
            const rect = this.canvas.getBoundingClientRect();
            const isLeft = event.clientX < rect.left + rect.width * 0.5;
            if (isLeft) {
                this.touchLeftPointers.add(event.pointerId);
            } else {
                this.touchRightPointers.add(event.pointerId);
            }
        };

        this.onPointerEnd = (event) => {
            this.touchLeftPointers.delete(event.pointerId);
            this.touchRightPointers.delete(event.pointerId);
        };

        if (typeof window !== 'undefined') {
            window.addEventListener('keydown', this.onKeyDown);
            window.addEventListener('keyup', this.onKeyUp);
            window.addEventListener('blur', this.onWindowBlur);
        }
        if (this.canvas) {
            this.canvas.addEventListener('pointerdown', this.onPointerDown);
            window.addEventListener('pointerup', this.onPointerEnd);
            window.addEventListener('pointercancel', this.onPointerEnd);
        }
    }

    setVirtualFlipper(side, held) {
        if (side === 'left') {
            this.virtualLeftFlipper = Boolean(held);
        } else if (side === 'right') {
            this.virtualRightFlipper = Boolean(held);
        }
    }

    setVirtualPlungerHeld(held) {
        const next = Boolean(held);
        if (this.virtualPlungerHeld && !next && this.plungerKeys.size === 0 && this.plungerPull > 0.01) {
            this.pendingPlungerRelease = true;
        }
        this.virtualPlungerHeld = next;
    }

    setVirtualPlungerPull(pull) {
        this.virtualPlungerPull = Math.max(0, Math.min(1, Number(pull) || 0));
        this.plungerPull = this.virtualPlungerPull;
    }

    triggerVirtualPlungerRelease() {
        this.virtualPlungerHeld = false;
        this.virtualPlungerPull = null;
        if (this.plungerPull <= 0.05) {
            this.plungerPull = 0.85;
        }
        this.pendingPlungerRelease = true;
    }

    triggerVirtualNudge(direction) {
        if (direction === 'left') {
            this.pendingNudgeLeft = true;
        } else if (direction === 'right') {
            this.pendingNudgeRight = true;
        } else if (direction === 'up') {
            this.pendingNudgeUp = true;
        }
    }

    triggerStart() {
        this.pendingStart = true;
    }

    triggerRestart() {
        this.pendingRestart = true;
    }

    sampleInput(dt = 1 / 60) {
        const charging = this.plungerKeys.size > 0 || this.virtualPlungerHeld;
        if (charging) {
            this.plungerPull = Math.min(1, this.plungerPull + Math.max(0, dt) * 1.35);
        } else if (this.virtualPlungerPull != null) {
            this.plungerPull = this.virtualPlungerPull;
        } else if (!this.pendingPlungerRelease) {
            this.plungerPull = 0;
        }

        const snapshot = {
            leftFlipperHeld:
                this.leftKeys.size > 0 || this.touchLeftPointers.size > 0 || this.virtualLeftFlipper,
            rightFlipperHeld:
                this.rightKeys.size > 0 || this.touchRightPointers.size > 0 || this.virtualRightFlipper,
            plungerPull: this.plungerPull,
            plungerReleased: this.pendingPlungerRelease,
            nudgeLeft: this.pendingNudgeLeft,
            nudgeRight: this.pendingNudgeRight,
            nudgeUp: this.pendingNudgeUp,
            startPressed: this.pendingStart,
            restartPressed: this.pendingRestart,
        };

        if (this.pendingPlungerRelease) {
            this.plungerPull = 0;
            this.pendingPlungerRelease = false;
            this.virtualPlungerPull = null;
        }
        this.pendingNudgeLeft = false;
        this.pendingNudgeRight = false;
        this.pendingNudgeUp = false;
        this.pendingStart = false;
        this.pendingRestart = false;

        return snapshot;
    }

    destroy() {
        if (this.destroyed) {
            return;
        }
        this.destroyed = true;
        if (typeof window !== 'undefined') {
            window.removeEventListener('keydown', this.onKeyDown);
            window.removeEventListener('keyup', this.onKeyUp);
            window.removeEventListener('blur', this.onWindowBlur);
            window.removeEventListener('pointerup', this.onPointerEnd);
            window.removeEventListener('pointercancel', this.onPointerEnd);
        }
        if (this.canvas) {
            this.canvas.removeEventListener('pointerdown', this.onPointerDown);
        }
    }
}

export function createPinballInput(canvas, options = {}) {
    return new PinballInput(canvas, options);
}
