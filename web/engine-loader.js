// Browser and Node ES module loader wrapping the compiled PinballEngine WASM bridge.

export async function createPinballRuntime(options = {}) {
  const rawUrl = options.wasmModuleUrl;
  const wasmModuleUrl =
    rawUrl instanceof URL
      ? rawUrl.href
      : (rawUrl ?? new URL('../build/wasm/pck_wasm.js', import.meta.url).href);

  const wasmExports = await import(wasmModuleUrl);
  const createPckModule = wasmExports.default;
  if (typeof createPckModule !== 'function') {
    throw new Error(`Invalid WASM module at ${wasmModuleUrl}: missing default createPckModule factory`);
  }

  const mod = await createPckModule();
  const handle = mod._pck_engine_create();
  if (!handle) {
    throw new Error('Failed to create PinballEngine WASM instance');
  }

  let destroyed = false;

  function ensureAlive() {
    if (destroyed) {
      throw new Error('PinballRuntime instance has been destroyed');
    }
  }

  return {
    loadTableJson(jsonString) {
      ensureAlive();
      if (typeof jsonString !== 'string') {
        return { ok: false, error: 'Table JSON must be a string' };
      }
      const byteLength = mod.lengthBytesUTF8(jsonString) + 1;
      const ptr = mod._malloc(byteLength);
      if (!ptr) {
        return { ok: false, error: 'WASM memory allocation failed while loading table JSON' };
      }
      try {
        mod.stringToUTF8(jsonString, ptr, byteLength);
        const ok = mod._pck_engine_load_table_json(handle, ptr) !== 0;
        if (ok) {
          return { ok: true };
        }
        const errorPtr = mod._pck_engine_last_error(handle);
        return { ok: false, error: mod.UTF8ToString(errorPtr) };
      } finally {
        mod._free(ptr);
      }
    },

    startGame() {
      ensureAlive();
      mod._pck_engine_start_game(handle);
    },

    resetGame() {
      ensureAlive();
      mod._pck_engine_reset_game(handle);
    },

    setInput({
      leftFlipperHeld = false,
      rightFlipperHeld = false,
      plungerPull = 0,
      plungerReleased = false,
      nudgeLeft = false,
      nudgeRight = false,
      nudgeUp = false,
      startPressed = false,
      restartPressed = false,
    } = {}) {
      ensureAlive();
      const clampedPull = Number.isFinite(plungerPull) ? Math.max(0, Math.min(1, plungerPull)) : 0;
      mod._pck_engine_set_input(
        handle,
        leftFlipperHeld ? 1 : 0,
        rightFlipperHeld ? 1 : 0,
        clampedPull,
        plungerReleased ? 1 : 0,
        nudgeLeft ? 1 : 0,
        nudgeRight ? 1 : 0,
        nudgeUp ? 1 : 0,
        startPressed ? 1 : 0,
        restartPressed ? 1 : 0,
      );
    },

    step(deltaSeconds) {
      ensureAlive();
      if (!Number.isFinite(deltaSeconds) || deltaSeconds <= 0) {
        return 0;
      }
      return mod._pck_engine_step(handle, deltaSeconds);
    },

    getRenderSnapshot() {
      ensureAlive();
      const ptr = mod._pck_engine_render_snapshot_json(handle);
      return JSON.parse(mod.UTF8ToString(ptr));
    },

    drainAudioCues() {
      ensureAlive();
      const ptr = mod._pck_engine_drain_audio_cues_json(handle);
      return JSON.parse(mod.UTF8ToString(ptr));
    },

    destroy() {
      if (destroyed) {
        return;
      }
      destroyed = true;
      mod._pck_engine_destroy(handle);
    },
  };
}
