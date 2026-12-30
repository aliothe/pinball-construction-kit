import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { createPinballRuntime } from '../web/engine-loader.js';

const starterJsonUrl = new URL('../assets/tables/classic_starter.json', import.meta.url);
const starterJson = await readFile(starterJsonUrl, 'utf8');

const runtime = await createPinballRuntime();

try {
  // 1. Load valid starter table
  const loadOk = runtime.loadTableJson(starterJson);
  assert.equal(loadOk.ok, true, `Expected classic_starter.json to load, got error: ${loadOk.error}`);

  // 2. Reject invalid JSON and verify prior valid table remains intact
  const loadBad = runtime.loadTableJson('{ bad json');
  assert.equal(loadBad.ok, false);
  assert.equal(typeof loadBad.error, 'string');
  assert.ok(loadBad.error.length > 0);

  const attractSnap = runtime.getRenderSnapshot();
  assert.equal(attractSnap.hud.phase, 'Attract');
  assert.equal(attractSnap.flippers.length, 2);
  assert.equal(attractSnap.bumpers.length, 3);

  // 3. Start game -> ReadyToLaunch with 1 ball in shooter lane
  runtime.startGame();
  const readySnap = runtime.getRenderSnapshot();
  assert.equal(readySnap.hud.phase, 'ReadyToLaunch');
  assert.equal(readySnap.balls.length, 1);
  assert.equal(readySnap.hud.ballNumber, 1);
  const startPos = readySnap.balls[0].position;

  // 4. Pull plunger, release, and step to launch ball onto playfield
  runtime.setInput({ plungerPull: 1.0 });
  const pullSteps = runtime.step(1 / 60);
  assert.equal(pullSteps, 4);

  const pulledSnap = runtime.getRenderSnapshot();
  assert.equal(pulledSnap.plungers.length, 1);
  assert.ok(pulledSnap.plungers[0].pullRatio > 0.9);

  runtime.setInput({ plungerPull: 1.0, plungerReleased: true });
  const releaseSteps = runtime.step(1 / 60);
  assert.equal(releaseSteps, 4);
  const releaseCues = runtime.drainAudioCues();
  const launchCuesOnRelease = releaseCues.filter((cue) => cue.soundKey === 'plunger_launch');
  assert.equal(
    launchCuesOnRelease.length,
    1,
    `Expected exactly 1 plunger_launch cue on single release step, got ${launchCuesOnRelease.length}`,
  );
  assert.equal(runtime.getRenderSnapshot().plungers[0].pullRatio, 0);
  assert.deepEqual(runtime.drainAudioCues(), [], 'Second drainAudioCues() call must return empty array');

  runtime.setInput({});
  for (let i = 0; i < 39; i += 1) {
    const steps = runtime.step(1 / 60);
    assert.ok(steps > 0);
    runtime.drainAudioCues();
  }

  const launchedSnap = runtime.getRenderSnapshot();
  assert.equal(launchedSnap.hud.phase, 'BallInPlay');
  assert.equal(launchedSnap.balls.length, 1);
  assert.equal(typeof launchedSnap.balls[0].position.z, 'number');
  assert.ok(Number.isFinite(launchedSnap.balls[0].position.z) && launchedSnap.balls[0].position.z >= 0);
  assert.equal(typeof launchedSnap.balls[0].velocity.vz, 'number');
  assert.ok(Number.isFinite(launchedSnap.balls[0].velocity.vz));
  const movedDist = Math.hypot(
    launchedSnap.balls[0].position.x - startPos.x,
    launchedSnap.balls[0].position.y - startPos.y,
  );
  assert.ok(movedDist > 50, `Expected ball to move onto playfield after launch, movedDist=${movedDist}`);

  // 5. Actuate left/right flippers and verify angle change
  const restLeftAngle = launchedSnap.flippers.find((f) => f.side === 'Left').currentAngleRad;
  const restRightAngle = launchedSnap.flippers.find((f) => f.side === 'Right').currentAngleRad;

  runtime.setInput({ leftFlipperHeld: true, rightFlipperHeld: true });
  for (let i = 0; i < 10; i += 1) {
    runtime.step(1 / 60);
  }
  const activeSnap = runtime.getRenderSnapshot();
  const activeLeftAngle = activeSnap.flippers.find((f) => f.side === 'Left').currentAngleRad;
  const activeRightAngle = activeSnap.flippers.find((f) => f.side === 'Right').currentAngleRad;
  assert.notEqual(activeLeftAngle, restLeftAngle);
  assert.notEqual(activeRightAngle, restRightAngle);

  // 6. Verify spiral-of-death clamping (large dt capped at 8 fixed steps)
  const cappedSteps = runtime.step(5.0);
  assert.equal(cappedSteps, 8);
} finally {
  // 7. Destroy is idempotent
  runtime.destroy();
  runtime.destroy();
}

console.log('WASM smoke test passed');
