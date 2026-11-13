const test = require('node:test');
const assert = require('node:assert/strict');

test('Actions profiles preserve explicit None, alternatives, chords and weapon overrides', async () => {
  const { parseActionsProfile, serializeActionsProfile } = await import('../actions-model.mjs');
  const input = [
    '[Actions]',
    'Enable=1',
    'ManageMenus=0',
    'Pointer=1',
    'SharedInteractFrames=8',
    'FutureOption=keep',
    '[Actions.Pad]',
    'Dodge = pad:south | key:q',
    'WeaponR = None',
    '[Actions.Kbm]',
    'Interact = key:leftctrl+key:e',
    '[Actions.Pad.Weapon.Bow]',
    'Dodge = pad:east',
  ].join('\n');

  const parsed = parseActionsProfile(input);
  assert.equal(parsed.options.enable, true);
  assert.equal(parsed.options.manageMenus, false);
  assert.equal(parsed.options.sharedInteractFrames, 8);
  assert.equal(parsed.options.extra.FutureOption, 'keep');
  assert.equal(parsed.devices.pad.base.WeaponR, 'None');
  assert.equal(parsed.devices.pad.weapons.Bow.Dodge, 'pad:east');

  const reloaded = parseActionsProfile(serializeActionsProfile(parsed));
  assert.deepEqual(reloaded, parsed);
});

test('Simple rows clear linked advanced entries when their merged binding changes', async () => {
  const { parseActionsProfile, setSimpleRowBinding, SIMPLE_ROWS } = await import('../actions-model.mjs');
  const profile = parseActionsProfile('[Actions]\nEnable=1\n[Actions.Pad]\nMenuConfirm=pad:east\nTownInteract=pad:north\n');
  const row = SIMPLE_ROWS.find(({ id }) => id === 'MenuConfirm');
  setSimpleRowBinding(profile, 'pad', row, 'pad:south');
  assert.equal(profile.devices.pad.base.MenuConfirm, 'pad:south');
  assert.equal(profile.devices.pad.base.TownInteract, undefined);
});

test('Action bindings accept runtime input syntax and enforce alternative/chord limits', async () => {
  const { validateActionBinding } = await import('../actions-model.mjs');
  assert.equal(validateActionBinding('pad:south | key:leftctrl+key:e'), true);
  assert.equal(validateActionBinding('None'), true);
  assert.equal(validateActionBinding('pad:south | pad:east | pad:west | pad:north'), false);
  assert.equal(validateActionBinding('key:a+key:b+key:c+key:d'), false);
  assert.equal(validateActionBinding('not-an-input'), false);
});