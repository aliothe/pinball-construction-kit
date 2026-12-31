import assert from 'node:assert/strict';
import fs from 'node:fs';
import { createPinballRuntime } from '../web/engine-loader.js';
import { analyzeTablePreflight, findFlipperFeedGuides } from '../web/playtest/table-preflight.js';
import { generateTableVisualProbes, runTablePlaytest } from '../web/playtest/table-playtester.js';

const classicTable = JSON.parse(fs.readFileSync('assets/tables/classic_starter.json', 'utf8'));
const customTable = JSON.parse(fs.readFileSync('tests/fixtures/minimal_custom_table.json', 'utf8'));

// 1. Preflight passes cleanly (0 errors) on both classic_starter and minimal_custom_table
{
    const preClassic = analyzeTablePreflight(classicTable);
    assert.equal(preClassic.passed, true, `classic_starter preflight errors: ${JSON.stringify(preClassic.errors)}`);
    assert.equal(preClassic.errors.length, 0);
    assert.equal(findFlipperFeedGuides(classicTable).length, 2);

    const preCustom = analyzeTablePreflight(customTable);
    assert.equal(preCustom.passed, true, `minimal_custom preflight errors: ${JSON.stringify(preCustom.errors)}`);
    assert.equal(preCustom.errors.length, 0);
    assert.equal(findFlipperFeedGuides(customTable).length, 2);
}

// 2. Preflight catches 6 injected defects
{
    // 2a. Duplicate ID
    const dup = structuredClone(classicTable);
    dup.bumpers[1].id = dup.bumpers[0].id;
    const rDup = analyzeTablePreflight(dup);
    assert.equal(rDup.passed, false);
    assert.ok(rDup.errors.some((e) => e.code === 'DUPLICATE_ID'));

    // 2b. Bumper-to-bumper pinch trap (< 2 * ballRadius + 1)
    const pinch = structuredClone(classicTable);
    pinch.bumpers[1].position = {
        x: pinch.bumpers[0].position.x + pinch.bumpers[0].radius + pinch.bumpers[1].radius + 10,
        y: pinch.bumpers[0].position.y,
    };
    const rPinch = analyzeTablePreflight(pinch);
    assert.equal(rPinch.passed, false);
    assert.ok(rPinch.errors.some((e) => e.code === 'PINCH_TRAP'));

    // 2c. Undrainable narrow flipper gap
    const narrowGap = structuredClone(classicTable);
    narrowGap.flippers[0].pivot.x = 128;
    narrowGap.flippers[1].pivot.x = 232;
    const rGap = analyzeTablePreflight(narrowGap);
    assert.equal(rGap.passed, false);
    assert.ok(rGap.errors.some((e) => e.code === 'UNDRAINABLE_FLIPPER_GAP'));

    // 2d. Flipper out-of-bounds sweep
    const oobFlipper = structuredClone(classicTable);
    oobFlipper.flippers[0].pivot = { x: 8, y: 790 };
    const rFlip = analyzeTablePreflight(oobFlipper);
    assert.equal(rFlip.passed, false);
    assert.ok(rFlip.errors.some((e) => e.code === 'FLIPPER_OUT_OF_BOUNDS'));

    // 2e. Out-of-bounds plunger
    const oobPlunger = structuredClone(classicTable);
    oobPlunger.plunger.position.y = oobPlunger.playfield.height + 12;
    const rPlung = analyzeTablePreflight(oobPlunger);
    assert.equal(rPlung.passed, false);
    assert.ok(rPlung.errors.some((e) => e.code === 'PLUNGER_OUT_OF_BOUNDS'));

    // 2f. Floating disconnected ramp Z-entry
    const floatRamp = structuredClone(classicTable);
    floatRamp.ramps[0].points[0].z = 26;
    const rRamp = analyzeTablePreflight(floatRamp);
    assert.equal(rRamp.passed, false);
    assert.ok(rRamp.errors.some((e) => e.code === 'RAMP_DISCONNECTED_ENTRY'));
}

// 3. Automated WASM playtester + visual probe generator on both tables
const rt = await createPinballRuntime();
try {
    for (const [label, tableDef] of [
        ['classic_starter', classicTable],
        ['minimal_custom', customTable],
    ]) {
        const res = await runTablePlaytest(rt, tableDef, { soakTicks: 1200, sampleEvery: 120 });
        assert.equal(res.passed, true, `${label} playtest failed: ${JSON.stringify(res.errors)}`);
        assert.equal(res.lifecycle.passed, true, `${label} lifecycle failed`);
        assert.equal(res.determinism.passed, true, `${label} determinism failed`);
        assert.ok(res.soak.maxScore > 0, `${label} soak scored > 0 (${res.soak.maxScore})`);
        assert.ok(res.soak.maxStuck <= 180, `${label} maxStuck=${res.soak.maxStuck}`);
        assert.ok(res.sampledFrames.length > 0, `${label} sampledFrames captured`);

        const { frames, probes } = generateTableVisualProbes(tableDef);
        assert.ok(frames.length >= 8, `${label} visual probes count (${frames.length})`);
        assert.ok(probes.bottomFlippers.length >= 2, `${label} bottomFlippers probe`);
        assert.ok(probes.inlaneGuides.length >= 2, `${label} inlaneGuides probe`);
        assert.equal(probes.hasRamps, (tableDef.ramps || []).length > 0, `${label} hasRamps probe`);
    }
} finally {
    rt.destroy();
}

console.log('playtest core tests passed');
