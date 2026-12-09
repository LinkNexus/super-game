// Drives supergame-web-sim through its JS API, the way web/frontend will.
// Usage: node test_web_sim.mjs <path to supergame-web-sim.mjs>
import assert from "node:assert/strict";
import { pathToFileURL } from "node:url";

const { default: createModule } = await import(
  pathToFileURL(process.argv[2]).href
);
const Module = await createModule();

const {
  PLAYERS_ENTRANCE,
  ENEMIES_ENTRANCE,
  FIGHT_ENEMIES,
  BOSS_ENTRANCE,
  FIGHT_BOSS,
  WON,
  GAME_OVER,
} = Module.CoopGamePhase;
const { SHOOT, UP } = Module.Button;

let failures = 0;
function test(name, fn) {
  try {
    fn();
    console.log(`PASS ${name}`);
  } catch (e) {
    failures++;
    console.log(`FAIL ${name}\n  ${e.message ?? e}`);
  }
}

// Inputs and ids are always MAX_PLAYERS_ON_THIS_MACHINE slots, null-padded
// (a std::array of optionals on the C++ side).
const SLOTS = Module.MAX_PLAYERS_ON_THIS_MACHINE;
const padded = (values) => [...values, ...Array(SLOTS - values.length).fill(null)];
const NO_INPUT = padded([]);

function step(sim, inputs) {
  return JSON.parse(sim.step(JSON.stringify(inputs)));
}

// step() returns the bare CoopGameState/PvPGameState (no {type, payload}
// envelope): the TS LocalSession tags it with the mode it started.
test("coop: step returns a CoopGameState", () => {
  const sim = new Module.WebSim();
  sim.startCoop2D(1);
  const state = step(sim, NO_INPUT);

  assert.equal(state.type, undefined, "got an envelope");
  assert.equal(state.phase, PLAYERS_ENTRANCE);
  assert.equal(state.players.filter((p) => p !== null).length, 1);
  assert.ok(Array.isArray(state.enemies), "no enemies grid");
  sim.delete();
});

test("coop: the entrances end within 60 s of ticks", () => {
  const sim = new Module.WebSim();
  sim.startCoop2D(2);
  let state;
  for (let i = 0; i < 60 * 60; i++) {
    state = step(
      sim,
      padded([
        { buttons: SHOOT, player_id: 1 },
        { buttons: 0, player_id: 2 },
      ]),
    );
    if (state.phase !== PLAYERS_ENTRANCE && state.phase !== ENEMIES_ENTRANCE) break;
  }
  assert.notEqual(state.phase, PLAYERS_ENTRANCE);
  assert.notEqual(state.phase, ENEMIES_ENTRANCE);
  sim.delete();
});

test("coop: getPlayerIds is the local players' ids, null-padded", () => {
  const sim = new Module.WebSim();
  sim.startCoop2D(2);
  assert.deepEqual(JSON.parse(sim.getPlayerIds()), padded([1, 2]));
  // Restarting (e.g. back to the menu) must not keep the old second id.
  sim.startCoop2D(1);
  assert.deepEqual(JSON.parse(sim.getPlayerIds()), padded([1]));
  sim.delete();
});

test("pvp: getPlayerIds gives one distinct id per local player", () => {
  const sim = new Module.WebSim();
  sim.startPvP2D(2, 1);
  const ids = JSON.parse(sim.getPlayerIds());
  assert.equal(ids.length, SLOTS);
  const set = ids.filter((id) => id !== null);
  assert.equal(set.length, 2);
  assert.notEqual(set[0], set[1]);
  sim.delete();
});

// The C++ exception reaches JS opaque (a WebAssembly.Exception with no
// message), so this can only check that something was thrown.
test("pvp: more players than this machine's seats throws", () => {
  const sim = new Module.WebSim();
  const teamSize = SLOTS; // two teams of SLOTS is always one team too many
  assert.throws(() => sim.startPvP2D(2, teamSize));
  sim.delete();
});

test("pvp: 1v1 returns a PvPGameState with two teams", () => {
  const sim = new Module.WebSim();
  sim.startPvP2D(2, 1);
  const state = step(sim, NO_INPUT);

  assert.equal(state.type, undefined, "got an envelope");
  assert.equal(state.teams.filter((t) => t !== null).length, 2);
  sim.delete();
});

// --- 3D (Rail) coop, local only (L48a) --------------------------------------

/// Steps with @p inputs until @p done(state) or @p maxTicks, returning the
/// last state.
function stepUntil(sim, inputs, done, maxTicks) {
  let state;
  for (let i = 0; i < maxTicks; i++) {
    state = step(sim, inputs);
    if (done(state)) break;
  }
  return state;
}

test("rail coop: step returns a CoopGameState", () => {
  const sim = new Module.WebSim();
  sim.startCoop3D(1);
  const state = step(sim, NO_INPUT);

  assert.equal(state.type, undefined, "got an envelope");
  assert.equal(state.phase, PLAYERS_ENTRANCE);
  assert.equal(state.players.filter((p) => p !== null).length, 1);
  assert.deepEqual(JSON.parse(sim.getPlayerIds()), padded([1]));
  sim.delete();
});

test("rail coop: more players than this machine's seats throws", () => {
  const sim = new Module.WebSim();
  // Not a TypeError: that would only mean startCoop3D doesn't exist.
  assert.throws(() => sim.startCoop3D(SLOTS + 1), (e) => !(e instanceof TypeError));
  sim.delete();
});

// Up only means something on Rail: there the player leaves y = 0; on Flat
// the same button does nothing.
function yAfterHoldingUp(start) {
  const sim = new Module.WebSim();
  start(sim);
  const fight = stepUntil(sim, NO_INPUT, (s) => s.phase === FIGHT_ENEMIES, 60 * 60);
  assert.equal(fight.phase, FIGHT_ENEMIES, "never reached the fight");
  const before = fight.players[0].position.y;

  const after = stepUntil(sim, padded([{ buttons: UP, player_id: 1 }]), () => false, 30);
  sim.delete();
  return after.players[0].position.y - before;
}

test("rail coop: holding Up raises the player", () => {
  assert.ok(yAfterHoldingUp((sim) => sim.startCoop3D(1)) > 0);
});

test("flat coop: Up still does nothing", () => {
  assert.equal(yAfterHoldingUp((sim) => sim.startCoop2D(1)), 0);
});

test("rail coop: an idle match reaches GAME_OVER", () => {
  const sim = new Module.WebSim();
  sim.startCoop3D(1);
  const state = stepUntil(sim, NO_INPUT, (s) => s.phase === GAME_OVER, 150 * 60);
  assert.equal(state.phase, GAME_OVER);
  sim.delete();
});

// Switching worlds on the same WebSim (back to the menu, pick the other one).
test("coop: restarting switches between 2D and 3D", () => {
  const sim = new Module.WebSim();
  sim.startCoop3D(2);
  step(sim, NO_INPUT);
  sim.startCoop2D(1);
  const state = step(sim, NO_INPUT);
  assert.equal(state.players.filter((p) => p !== null).length, 1);
  assert.equal(state.phase, PLAYERS_ENTRANCE);
  sim.delete();
});

// --- Debug hooks (L90): dev-only shortcuts, local coop only -----------------

for (const [name, start] of [
  ["flat", (sim) => sim.startCoop2D(1)],
  ["rail", (sim) => sim.startCoop3D(1)],
]) {
  test(`debug (${name}): killing every enemy brings the boss`, () => {
    const sim = new Module.WebSim();
    start(sim);
    stepUntil(sim, NO_INPUT, (s) => s.phase === FIGHT_ENEMIES, 60 * 60);
    sim.debugKillAllEnemies();
    const state = stepUntil(sim, NO_INPUT, (s) => s.phase === BOSS_ENTRANCE, 60);
    assert.equal(state.phase, BOSS_ENTRANCE);
    sim.delete();
  });

  test(`debug (${name}): boss health 0 wins the match`, () => {
    const sim = new Module.WebSim();
    start(sim);
    sim.debugKillAllEnemies();
    const fight = stepUntil(sim, NO_INPUT, (s) => s.phase === FIGHT_BOSS, 120 * 60);
    assert.equal(fight.phase, FIGHT_BOSS, "never reached the boss fight");

    sim.debugSetBossHealthFraction(0.5);
    const half = step(sim, NO_INPUT);
    assert.ok(half.boss.health <= half.boss.max_health / 2);

    sim.debugSetBossHealthFraction(0);
    assert.equal(step(sim, NO_INPUT).phase, WON);
    sim.delete();
  });

  test(`debug (${name}): god mode keeps the player's lives up`, () => {
    const sim = new Module.WebSim();
    start(sim);
    sim.godMode = true;
    let state = stepUntil(sim, NO_INPUT, (s) => s.phase === FIGHT_ENEMIES, 60 * 60);
    for (let i = 0; i < 30 * 60 && state.phase === FIGHT_ENEMIES; i++) {
      state = step(sim, NO_INPUT);
      assert.ok(state.players[0].lives > 0, `died at tick ${i}`);
    }
    sim.delete();
  });
}

// A new match starts without god mode, so it never leaks into a normal game.
test("debug: starting a match turns god mode off", () => {
  const sim = new Module.WebSim();
  sim.startCoop2D(1);
  sim.godMode = true;
  sim.startCoop2D(1);
  assert.equal(sim.godMode, false);
  sim.delete();
});

// PvP has no formation, boss or god mode: the hooks do nothing there.
test("debug: the hooks are harmless in PvP", () => {
  const sim = new Module.WebSim();
  sim.startPvP2D(2, 1);
  sim.debugKillAllEnemies();
  sim.debugSetBossHealthFraction(0);
  sim.godMode = true;
  const state = step(sim, NO_INPUT);
  assert.equal(state.teams.filter((t) => t !== null).length, 2);
  sim.delete();
});

console.log(failures ? `${failures} failed` : "all passed");
process.exit(failures ? 1 : 0);
