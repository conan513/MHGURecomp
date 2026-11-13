export const WEAPON_CLASSES = [
  'GreatSword', 'SnS', 'Hammer', 'Lance', 'HBG', 'LBG', 'LongSword', 'SwitchAxe',
  'Gunlance', 'Bow', 'DualBlades', 'Horn', 'InsectGlaive', 'ChargeBlade', 'Prowler',
];

export const SIMPLE_ROWS = [
  { group: 'Hunt and town', id: 'AttackX', label: 'Attack X / draw weapon', members: ['TownX'] },
  { group: 'Hunt and town', id: 'AttackA', label: 'Attack A, weapon out' },
  { group: 'Hunt and town', id: 'ChordXA', label: 'X + A together' },
  { group: 'Hunt and town', id: 'Dodge', label: 'Dodge / roll' },
  { group: 'Hunt and town', id: 'Crouch', label: 'Crouch, standing still' },
  { group: 'Hunt and town', id: 'ItemBarRight', label: 'Item bar: next item, L held' },
  { group: 'Hunt and town', id: 'ItemBarLeft', label: 'Item bar: previous item, L held' },
  { group: 'Hunt and town', id: 'ItemUse', label: 'Use item / sheathe', members: ['TownY'] },
  { group: 'Hunt and town', id: 'Interact', label: 'Gather / open / talk, weapon away' },
  { group: 'Hunt and town', id: 'Dash', label: 'Sprint', members: ['TownRun'] },
  { group: 'Hunt and town', id: 'WeaponR', label: 'Weapon action: guard, charge, aim' },
  { group: 'Hunt and town', id: 'FieldL', label: 'L button: camera, item select', members: ['TownL'] },
  { group: 'Hunt and town', id: 'FieldZL', label: 'ZL button', members: ['TownZL'] },
  { group: 'Hunt and town', id: 'FieldZR', label: 'ZR button', members: ['TownZR'] },
  { group: 'Hunt and town', id: 'CrossUp', label: 'D-pad up', members: ['TownUp'] },
  { group: 'Hunt and town', id: 'CrossDown', label: 'D-pad down', members: ['TownDown'] },
  { group: 'Hunt and town', id: 'CrossLeft', label: 'D-pad left', members: ['TownLeft'] },
  { group: 'Hunt and town', id: 'CrossRight', label: 'D-pad right', members: ['TownRight'] },
  { group: 'Hunt and town', id: 'FieldL3', label: 'Left stick click', members: ['TownL3', 'MenuL3'] },
  { group: 'Hunt and town', id: 'FieldR3', label: 'Right stick click', members: ['TownR3', 'MenuR3'] },
  { group: 'Hunt and town', id: 'Pause', label: 'Start menu', members: ['MenuPlus', 'TownPlus'] },
  { group: 'Hunt and town', id: 'Map', label: 'Minus button', members: ['MenuMinus', 'TownMinus'] },
  { group: 'Menus', id: 'MenuConfirm', label: 'Confirm / talk / examine', members: ['TownInteract'] },
  { group: 'Menus', id: 'MenuCancel', label: 'Cancel / back', members: ['TownCancel'] },
  { group: 'Menus', id: 'MenuX', label: 'Menu action X' },
  { group: 'Menus', id: 'MenuY', label: 'Menu action Y' },
  { group: 'Menus', id: 'MenuUp', label: 'Menu up' },
  { group: 'Menus', id: 'MenuDown', label: 'Menu down' },
  { group: 'Menus', id: 'MenuLeft', label: 'Menu left' },
  { group: 'Menus', id: 'MenuRight', label: 'Menu right' },
  { group: 'Menus', id: 'MenuTabL', label: 'Tab left' },
  { group: 'Menus', id: 'MenuTabR', label: 'Tab right' },
  { group: 'Menus', id: 'MenuPageL', label: 'Page left' },
  { group: 'Menus', id: 'MenuPageR', label: 'Page right' },
];

export const ACTIONS_BY_CONTEXT = {
  hunt: [
    ['AttackX', 'Attack X / draw weapon'], ['AttackA', 'Attack A, weapon out'], ['ChordXA', 'X + A together'],
    ['Dodge', 'Dodge / roll'], ['Crouch', 'Crouch, standing still'], ['ItemUse', 'Use item / sheathe'],
    ['Interact', 'Gather / open / talk, weapon away'], ['Dash', 'Sprint'], ['WeaponR', 'Weapon action: guard, charge, aim'],
    ['FieldZR', 'ZR button'], ['FieldL', 'L button: camera, item select'], ['ItemBarRight', 'Item bar: next item, L held'],
    ['ItemBarLeft', 'Item bar: previous item, L held'], ['FieldZL', 'ZL button'], ['CrossUp', 'D-pad up'],
    ['CrossDown', 'D-pad down'], ['CrossLeft', 'D-pad left'], ['CrossRight', 'D-pad right'],
    ['FieldL3', 'Left stick click'], ['FieldR3', 'Right stick click'], ['Pause', 'Start menu'], ['Map', 'Minus button'],
  ],
  menus: [
    ['MenuConfirm', 'Confirm'], ['MenuCancel', 'Cancel / back'], ['MenuX', 'Menu action X'], ['MenuY', 'Menu action Y'],
    ['MenuUp', 'Up'], ['MenuDown', 'Down'], ['MenuLeft', 'Left'], ['MenuRight', 'Right'],
    ['MenuTabL', 'Tab left'], ['MenuTabR', 'Tab right'], ['MenuPageL', 'Page left'], ['MenuPageR', 'Page right'],
    ['MenuPlus', 'Plus button'], ['MenuMinus', 'Minus button'], ['MenuL3', 'Left stick click'], ['MenuR3', 'Right stick click'],
  ],
  town: [
    ['TownInteract', 'Talk / interact'], ['TownCancel', 'Cancel'], ['TownX', 'X button'], ['TownY', 'Y button'],
    ['TownRun', 'Run'], ['TownZR', 'ZR button'], ['TownL', 'L button'], ['TownZL', 'ZL button'],
    ['TownUp', 'D-pad up'], ['TownDown', 'D-pad down'], ['TownLeft', 'D-pad left'], ['TownRight', 'D-pad right'],
    ['TownL3', 'Left stick click'], ['TownR3', 'Right stick click'], ['TownPlus', 'Plus button'], ['TownMinus', 'Minus button'],
  ],
};

export const DEFAULT_ACTIONS_INI = '[Actions]\nEnable=1\nManageMenus=1\n';

const OPTION_KEYS = {
  enable: 'Enable',
  manageMenus: 'ManageMenus',
  pointer: 'Pointer',
  splitDashWeaponR: 'SplitDashWeaponR',
  sheathedAttackA: 'SheathedAttackA',
  sharedInteractFrames: 'SharedInteractFrames',
  log: 'Log',
  scheme: 'Scheme',
  layout: 'Layout',
};

const normalize = (value) => value.toLowerCase().replace(/[\s_-]/g, '');
const parseBool = (value) => /^(1|true|on|yes)$/i.test(value.trim());

export function parseActionsProfile(text = '') {
  const profile = {
    options: {
      enable: true,
      manageMenus: true,
      pointer: false,
      splitDashWeaponR: false,
      sheathedAttackA: false,
      sharedInteractFrames: 0,
      log: false,
      scheme: 'Auto',
      layout: 'Auto',
      extra: {},
    },
    devices: {
      pad: { base: {}, weapons: {} },
      kbm: { base: {}, weapons: {} },
    },
    extraSections: [],
  };
  let section = '';
  let target = null;

  for (const rawLine of text.split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line.startsWith(';') || line.startsWith('#')) continue;
    if (line.startsWith('[') && line.includes(']')) {
      section = line.slice(1, line.indexOf(']')).trim();
      const parts = section.split('.');
      if (normalize(section) === 'actions') {
        target = { type: 'options' };
      } else if (normalize(parts[0]) === 'actions' && ['pad', 'kbm'].includes(normalize(parts[1] ?? ''))) {
        const deviceName = normalize(parts[1]) === 'pad' ? 'pad' : 'kbm';
        const weaponMarker = normalize(parts[2] ?? '');
        const weapon = weaponMarker === 'weapon' ? parts.slice(3).join('.') : '';
        const knownWeapon = WEAPON_CLASSES.find((name) => normalize(name) === normalize(weapon));
        if (weaponMarker === 'weapon' && knownWeapon) {
          profile.devices[deviceName].weapons[knownWeapon] ??= {};
          target = { type: 'bindings', device: deviceName, weapon: knownWeapon };
        } else if (!parts[2]) {
          target = { type: 'bindings', device: deviceName, weapon: '' };
        } else {
          target = null;
          profile.extraSections.push({ name: section, entries: [] });
        }
      } else {
        target = null;
        profile.extraSections.push({ name: section, entries: [] });
      }
      continue;
    }
    if (!target) {
      const extra = profile.extraSections.at(-1);
      if (extra) extra.entries.push(rawLine);
      continue;
    }
    const separator = line.indexOf('=');
    if (separator < 0) continue;
    const key = line.slice(0, separator).trim();
    const value = line.slice(separator + 1).replace(/\s+[;#].*$/, '').trim();
    if (target.type === 'options') {
      const known = Object.entries(OPTION_KEYS).find(([, iniKey]) => normalize(iniKey) === normalize(key));
      if (!known) {
        profile.options.extra[key] = value;
      } else {
        const [id] = known;
        if (['enable', 'manageMenus', 'pointer', 'splitDashWeaponR', 'sheathedAttackA', 'log'].includes(id)) {
          profile.options[id] = parseBool(value);
        } else if (id === 'sharedInteractFrames') {
          const parsed = Number.parseInt(value, 10);
          profile.options[id] = Number.isFinite(parsed) ? Math.min(30, Math.max(0, parsed)) : 0;
        } else if (id === 'scheme') {
          profile.options[id] = /^(controller|pad)$/i.test(value) ? 'Controller' : /^(keyboard|kbm)$/i.test(value) ? 'Keyboard' : 'Auto';
        } else {
          profile.options[id] = /^(simple|advanced)$/i.test(value) ? value[0].toUpperCase() + value.slice(1).toLowerCase() : 'Auto';
        }
      }
    } else {
      const bindings = target.weapon
        ? profile.devices[target.device].weapons[target.weapon]
        : profile.devices[target.device].base;
      bindings[key] = value;
    }
  }
  return profile;
}

export function serializeActionsProfile(profile) {
  const { options } = profile;
  const lines = ['[Actions]', `Enable=${options.enable ? 1 : 0}`, `ManageMenus=${options.manageMenus ? 1 : 0}`];
  if (options.pointer) lines.push('Pointer=1');
  if (options.splitDashWeaponR) lines.push('SplitDashWeaponR=1');
  if (options.sheathedAttackA) lines.push('SheathedAttackA=1');
  if (options.sharedInteractFrames) lines.push(`SharedInteractFrames=${options.sharedInteractFrames}`);
  if (options.log) lines.push('Log=1');
  if (options.scheme !== 'Auto') lines.push(`Scheme=${options.scheme}`);
  if (options.layout !== 'Auto') lines.push(`Layout=${options.layout}`);
  for (const [key, value] of Object.entries(options.extra)) lines.push(`${key}=${value}`);

  for (const device of ['pad', 'kbm']) {
    const label = device === 'pad' ? 'Pad' : 'Kbm';
    appendBindingSection(lines, `Actions.${label}`, profile.devices[device].base);
    for (const weapon of WEAPON_CLASSES) {
      const bindings = profile.devices[device].weapons[weapon];
      if (bindings) appendBindingSection(lines, `Actions.${label}.Weapon.${weapon}`, bindings);
    }
  }
  for (const section of profile.extraSections) {
    lines.push('', `[${section.name}]`, ...section.entries);
  }
  return `${lines.join('\n')}\n`;
}

function appendBindingSection(lines, name, bindings) {
  const entries = Object.entries(bindings);
  if (!entries.length) return;
  lines.push('', `[${name}]`);
  for (const [key, value] of entries) lines.push(`${key} = ${value}`);
}

export function actionBinding(profile, device, action, weapon = '') {
  const deviceProfile = profile.devices[device];
  return (weapon && deviceProfile.weapons[weapon]?.[action]) ?? deviceProfile.base[action];
}

export function setActionBinding(profile, device, action, value, weapon = '') {
  const target = weapon
    ? (profile.devices[device].weapons[weapon] ??= {})
    : profile.devices[device].base;
  if (value === undefined) delete target[action];
  else target[action] = value;
  if (weapon && Object.keys(target).length === 0) delete profile.devices[device].weapons[weapon];
}

export function setSimpleRowBinding(profile, device, row, value) {
  setActionBinding(profile, device, row.id, value);
  for (const member of row.members ?? []) setActionBinding(profile, device, member, undefined);
}

export function validateActionBinding(value) {
  if (value === 'None') return true;
  const alternatives = value.split('|').map((part) => part.trim());
  if (!value.trim() || alternatives.length > 3 || alternatives.some((alternative) => !alternative)) return false;
  return alternatives.every((alternative) => {
    const inputs = alternative.split('+').map((part) => part.trim());
    if (inputs.length > 3 || inputs.some((input) => !input)) return false;
    return inputs.every((input) => /^(key:.+|mouse:.+|pad:.+|sw(?:\.(?:pad|kbm))?:.+)$/i.test(input));
  });
}