import { invoke } from '@tauri-apps/api/core';
import { getCurrentWindow } from '@tauri-apps/api/window';
import {
  ACTIONS_BY_CONTEXT,
  DEFAULT_ACTIONS_INI,
  SIMPLE_ROWS,
  WEAPON_CLASSES,
  parseActionsProfile,
  serializeActionsProfile,
  setActionBinding,
  setSimpleRowBinding,
  validateActionBinding,
} from './actions-model.mjs';

const hasTauriRuntime = Boolean(window.__TAURI_INTERNALS__);
const currentWindow = hasTauriRuntime ? getCurrentWindow() : null;
const invokeLauncher = (command, args) => hasTauriRuntime
  ? invoke(command, args)
  : Promise.reject(new Error('Mod downloads and details are available in the desktop launcher.'));
const launcher = Object.freeze({
  getAppState: () => invokeLauncher('get_app_state'),
  loadSettings: () => invokeLauncher('get_settings'),
  getDefaults: () => invokeLauncher('get_defaults'),
  getActionsProfile: () => invokeLauncher('get_actions_profile'),
  saveSettings: (settings) => invokeLauncher('save_launcher_settings', { settings }),
  saveActionsProfile: (profile) => invokeLauncher('save_actions_profile', { profile }),
  launchGame: () => invokeLauncher('launch_game'),
  openIni: () => invokeLauncher('open_ini'),
  getMods: () => invokeLauncher('get_gamebanana_mods'),
  getModDetails: (modId) => invokeLauncher('get_gamebanana_mod_details', { modId }),
  installMod: (modId, fileIds) => invokeLauncher('install_gamebanana_mod', { modId, fileIds }),
  removeMod: (modId) => invokeLauncher('remove_gamebanana_mod', { modId }),
  windowAction: (action) => {
    if (!hasTauriRuntime) return Promise.reject(new Error('Window controls are only available in the desktop launcher.'));
    return action === 'minimize' ? currentWindow.minimize() : currentWindow.close();
  },
});

const categories = [
  { id: 'display', title: 'Display', icon: '◈' },
  { id: 'graphics', title: 'Graphics', icon: '◇' },
  { id: 'hdr', title: 'HDR', icon: '◐' },
  { id: 'controller', title: 'Controller', icon: '◉' },
  { id: 'actions', title: 'Game Actions', icon: '⌘' },
  { id: 'audio', title: 'Audio', icon: '♫' },
  { id: 'keyboardMouse', title: 'Keyboard/Mouse', icon: '⌘' },
  { id: 'multiplayer', title: 'Multiplayer', icon: '◎' },
  { id: 'gameplay', title: 'Gameplay', icon: '⚔' },
  { id: 'application', title: 'Application', icon: '⚙' },
  { id: 'dualScreen', title: 'Dual Screen', icon: '▥' },
];

const controlIslands = [{
  title: 'Mouse',
  fields: [
    'mouseSensitivity', 'mouseSensitivityY', 'mouseInvertY', 'mouseSmoothing',
    'mouseCapture', 'menuMouse', 'mouseInput',
  ],
}];

const categoryFields = {
  display: ['mode', 'resolution', 'renderResolution', 'aspectRatio', 'fov', 'uiAnchor'],
  graphics: [
    'msaa', 'fxaa', 'fxaaMode', 'ssao', 'fsr', 'fsrQuality', 'fsrSharpness',
    'fsrObjectMotion', 'fsrReactive', 'fsrAnimSurf', 'drawDistance', 'smoothGradients',
    'anisotropicFiltering', 'fixKerning', 'fixWalkCycle', 'boldText', 'compatibilityMode',
    'upscalerMethod', 'showFps', 'showBattery', 'showTemperature', 'fps', 'vsync',
    'shaderPrewarm', 'loadingIndicator', 'jit',
  ],
  hdr: [
    'hdr', 'hdrPeak', 'hdrGame', 'hdrUi', 'hdrToneMapper', 'hdrGamma', 'hdrExposure',
    'hdrHighlights', 'hdrShadows', 'hdrContrast', 'hdrSaturation', 'hdrHighlightSaturation',
    'hdrFlare', 'hdrBloom', 'hdrScene', 'hdrAnalysis', 'hdrFormat',
  ],
  controller: [
    'faceButtons', 'menuConfirm', 'buttonIcons', 'backgroundInput', 'rumble',
    'keyboardPrompts', 'comboInputWindow', 'leftStickDeadzone', 'rightStickDeadzone',
    'cameraKeySpeed', 'stickCameraSmoothing', 'controller', 'menuChord',
    'titleBackExit', 'pauseKey', 'forgeMenuKey',
  ],
  actions: [],
  audio: ['volume', 'muteInBackground', 'audioOutput', 'audioDevice'],
  keyboardMouse: [],
  multiplayer: [
    'hubServer', 'port', 'join', 'matchmakingKey', 'syncSmallMonsters', 'lagCompensation',
    'shareUrgentCredit', 'shareDeviantCredit', 'directConnection', 'autokickCheaters',
    'friendRequests', 'friendOnlineNotices', 'friendHubNotices', 'friendStatus',
    'ryuServers', 'ryuHost', 'ryuPassphrase', 'ryuServe', 'ryuServePort',
    'roomServer', 'roomPassword', 'roomName', 'roomHost', 'roomServe', 'roomServePort',
    'discordRichPresence', 'discordShowHunter',
  ],
  gameplay: ['villageQuestsInHub', 'hubHp', 'holdASend', 'bonusContent', 'hp1', 'hp2', 'hp3', 'hp4', 'quests'],
  application: [
    'language', 'menuTheme', 'menuScale', 'confirmExit', 'updates', 'saveLocation',
    'saveBackups', 'saveBackupsKept', 'backupLocation',
  ],
  dualScreen: ['secondDisplay'],
};

const fieldInfo = {
  mode: { label: 'Display mode', kind: 'select', options: ['Borderless', 'Fullscreen', 'Windowed'], help: 'Choose how the game occupies your display.' },
  resolution: {
    label: 'Display resolution',
    kind: 'preset',
    options: ['Desktop', '1280x720', '1600x900', '1920x1080', '2560x1080', '2560x1440', '3440x1440', '3840x2160', '5120x1440'],
    customType: 'text',
    placeholder: 'e.g. 1920x1080',
    help: 'Choose a common display size, or select Custom to enter another WxH resolution.',
  },
  renderResolution: {
    label: '3D render resolution',
    kind: 'preset',
    options: ['Auto', '1280x720', '1600x900', '1920x1080', '2560x1440', '3840x2160'],
    customType: 'text',
    placeholder: 'e.g. 1920x1080',
    help: 'Auto picks the largest resolution that fits your display.',
  },
  aspectRatio: {
    label: 'Aspect ratio',
    kind: 'preset',
    options: ['Auto', '16:9', '16:10', '21:9', '32:9'],
    customType: 'text',
    placeholder: 'e.g. 2.0 or 21:9',
    help: 'Choose a common screen shape, or select Custom to enter another ratio.',
  },
  fov: {
    label: 'Field of view',
    kind: 'preset',
    options: ['0.8', '0.9', '1.0', '1.1', '1.2', '1.3', '1.5', '2.0'],
    customType: 'number',
    min: 0.5,
    max: 2,
    step: 0.05,
    help: '1.0 uses the game default.',
  },
  uiAnchor: {
    label: 'HUD position on ultrawide',
    kind: 'select',
    options: ['Center', '21:9', '32:9', 'Edges'],
    help: 'Choose how far the HUD spreads toward the sides of an ultrawide display.',
  },
  msaa: { label: 'MSAA', kind: 'select', options: ['Off', '2x', '4x', '8x'], help: 'Multisample anti-aliasing.' },
  fxaa: { label: 'FXAA', kind: 'toggle', help: 'A lightweight post-processing anti-aliasing pass.' },
  fxaaMode: { label: 'FXAA mode', kind: 'select', options: ['Original', { label: '3.11', value: '3_11' }] },
  ssao: { label: 'SSAO', kind: 'toggle', help: 'Experimental depth-aware contact shadows, including around skybox edges. Needs scene depth, so flat 2D loading screens are unaffected; may reduce performance.' },
  smoothGradients: { label: 'Smooth gradients', kind: 'toggle', help: 'Uses higher-precision color for dark skies and soft glows; may cost GPU time.' },
  anisotropicFiltering: { label: 'Anisotropic filtering', kind: 'select', options: ['Off', '2x', '4x', '8x', '16x'], help: 'Improve texture sharpness at oblique viewing angles.' },
  fixKerning: { label: 'Text kerning and spacing', kind: 'toggle', help: 'Keep game text spacing even and apply kerning.' },
  fixWalkCycle: { label: 'Village walk cycle fix', kind: 'toggle', help: 'Smooth the village walk cycle lurch.' },
  boldText: { label: 'Bold game text', kind: 'toggle', help: 'Draw game text slightly thicker and wider.' },
  compatibilityMode: { label: 'Graphics compatibility mode', kind: 'toggle', help: 'Disable optional graphics features that can crash unstable drivers.' },
  upscalerMethod: { label: 'Upscaler method', kind: 'select', options: ['FSR3', 'SGSR2'], help: 'Choose temporal upscaling implementation.' },
  hdr: { label: 'HDR output', kind: 'toggle', help: 'Enable native HDR output and tune the picture for bright displays.' },
  hdrPeak: { label: 'Peak brightness', kind: 'number', min: 80, max: 10000, step: 10, help: 'Display peak brightness in nits.' },
  hdrGame: { label: 'Game brightness', kind: 'number', min: 48, max: 500, step: 1, help: 'Target luminance for the in-game picture.' },
  hdrUi: { label: 'UI brightness', kind: 'number', min: 48, max: 500, step: 1, help: 'Target luminance for the in-game UI.' },
  hdrToneMapper: { label: 'Tone mapper', kind: 'select', options: ['Vanilla', 'None', 'RenoDRT'], help: 'Choose the HDR tonemapping curve used for the game image.' },
  hdrGamma: { label: 'Gamma correction', kind: 'select', options: ['Off', '2.2', 'BT.1886'], help: 'Apply extra gamma adjustment for HDR display rendering.' },
  hdrExposure: { label: 'Exposure', kind: 'number', min: 0, max: 2, step: 0.05, help: 'Use a lower value for darker scenes or a higher value for brighter output.' },
  hdrHighlights: { label: 'Highlights', kind: 'number', min: 0, max: 100, step: 1, help: 'Adjust bright highlight intensity.' },
  hdrShadows: { label: 'Shadows', kind: 'number', min: 0, max: 100, step: 1, help: 'Adjust shadow brightness.' },
  hdrContrast: { label: 'Contrast', kind: 'number', min: 0, max: 100, step: 1, help: 'Adjust overall contrast.' },
  hdrSaturation: { label: 'Saturation', kind: 'number', min: 0, max: 100, step: 1, help: 'Adjust overall color saturation.' },
  hdrHighlightSaturation: { label: 'Highlight saturation', kind: 'number', min: 0, max: 100, step: 1, help: 'Tune saturated colours in bright highlights.' },
  hdrFlare: { label: 'Flare', kind: 'number', min: 0, max: 100, step: 1, help: 'Strength of flare bloom effects.' },
  hdrBloom: { label: 'Bloom', kind: 'number', min: 0, max: 100, step: 1, help: 'Overall bloom intensity.' },
  hdrScene: { label: 'Unclamped scene', kind: 'toggle', help: 'Allow scene values to exceed standard SDR clipping for HDR.' },
  hdrAnalysis: { label: 'HDR analysis', kind: 'toggle', help: 'Display the HDR analysis overlay while playing.' },
  hdrFormat: { label: 'HDR format', kind: 'select', options: ['Auto', 'HDR10', 'scRGB'], help: 'Choose the output HDR format for the display pipeline.' },
  fsr: { label: 'FSR 3.1', kind: 'toggle', help: 'AMD FidelityFX Super Resolution 3.1 temporal upscaling. Renders the 3D scene at a lower resolution and reconstructs it at the output resolution; the HUD stays full resolution. MSAA and FXAA are disabled while FSR is active.' },
  fsrQuality: { label: 'FSR 3.1 quality', kind: 'select', options: ['NativeAA', 'Quality', 'Balanced', 'Performance', 'UltraPerformance'], help: 'Higher quality renders closer to the output resolution; Performance modes render faster but look softer.' },
  fsrSharpness: { label: 'FSR sharpness', kind: 'number', min: 0, max: 1, step: 0.05, help: 'Sharpening strength, from off to strongest.' },
  fsrObjectMotion: { label: 'Object motion vectors', kind: 'toggle', help: 'Tracks moving characters and monsters to reduce temporal ghosting. Can be disabled if it causes issues.' },
  fsrReactive: { label: 'Reactive mask strength', kind: 'number', min: 0, max: 1, step: 0.05, help: 'Helps preserve detail on moving objects; set to 0 to disable.' },
  fsrAnimSurf: { label: 'Animated surface detection', kind: 'toggle', help: 'Detects texture-animated surfaces such as water to reduce ghosting.' },
  drawDistance: {
    label: 'Draw distance',
    kind: 'number',
    min: 0,
    max: 10,
    step: 0.25,
    help: 'Controls how far away people in villages and Hubs are drawn. 1 is the game default; 0 means no limit.',
  },
  fps: {
    label: 'Frame rate limit',
    kind: 'preset',
    options: ['30', '60', '75', '90', '120', '144', '165', '180', '240'],
    customType: 'number',
    min: 30,
    max: 240,
    step: 1,
    suffix: 'FPS',
  },
  vsync: { label: 'VSync', kind: 'toggle', help: 'Synchronize frames with your display refresh.' },
  showFps: { label: 'FPS counter', kind: 'toggle', help: 'Show a draggable frame-rate counter while playing.' },
  showBattery: { label: 'Battery indicator', kind: 'select', options: ['Off', 'WithFPS', 'ByItself'], help: 'Android-only battery charge display.' },
  showTemperature: { label: 'Temperature indicator', kind: 'select', options: ['Off', 'Celsius', 'Fahrenheit'], help: 'Android-only battery temperature display.' },
  shaderPrewarm: { label: 'Shader prewarm', kind: 'toggle', help: 'Translate game shaders in the background at startup to reduce first-use stutter. Initial startup takes longer and uses additional shader cache space.' },
  loadingIndicator: { label: 'Loading indicator', kind: 'toggle', help: 'Show the startup loading indicator.' },
  jit: { label: 'Native JIT', kind: 'toggle', help: 'Run Forge plugins and cheats as native code instead of interpreting them. Turn off if plugins or cheats crash.' },
  faceButtons: {
    label: 'Face button mapping',
    kind: 'select',
    options: [
      { label: 'Switch layout (by position)', value: 'Position' },
      { label: 'Match printed labels', value: 'Label' },
    ],
    help: 'Switch layout: the bottom button acts as B and the right button as A, whatever is printed on them. Match printed labels: an Xbox A button acts as A.',
  },
  menuConfirm: {
    label: 'Settings-menu confirm button',
    kind: 'select',
    options: [
      { label: 'Original', value: 'Original' },
      { label: 'Bottom button', value: 'South' },
      { label: 'Right button', value: 'East' },
    ],
    help: 'Changes confirmation only in the recomp settings menu.',
  },
  buttonIcons: {
    label: 'Button icons',
    kind: 'select',
    options: ['Xbox', 'Switch', 'PlayStation'],
  },
  backgroundInput: {
    label: 'Controller works in background',
    kind: 'toggle',
    help: 'Keep controller input active while another window is focused.',
  },
  rumble: {
    label: 'Controller rumble',
    kind: 'toggle',
    help: "Send the game's vibration to the connected controller.",
  },
  keyboardPrompts: {
    label: 'Keyboard button prompts',
    kind: 'toggle',
    help: 'Show keyboard and mouse button prompts when keyboard/mouse is the active input device.',
  },
  comboInputWindow: {
    label: 'Combo input window',
    kind: 'select',
    options: ['Lenient', 'Strict'],
    help: 'Lenient allows more time between inputs in a combo; Strict requires more precise timing.',
  },
  leftStickDeadzone: { label: 'Left stick deadzone (%)', kind: 'number', min: 0, max: 90, step: 1 },
  rightStickDeadzone: { label: 'Right stick deadzone (%)', kind: 'number', min: 0, max: 90, step: 1 },
  cameraKeySpeed: { label: 'Camera key speed', kind: 'number', min: 10, max: 720, step: 5, suffix: '°/s' },
  stickCameraSmoothing: { label: 'Stick camera smoothing', kind: 'toggle' },
  controller: { label: 'Controller', kind: 'text', placeholder: 'Auto', help: 'Leave Auto to use the most recently active controller.' },
  menuChord: { label: 'Settings menu chord', kind: 'toggle', help: 'Allow Plus + Minus, Start + Back, or Enter + Backspace to open the settings menu.' },
  titleBackExit: { label: 'Title Back asks to exit', kind: 'toggle' },
  pauseKey: { label: 'Pause key', kind: 'text', placeholder: 'Pause', help: 'Leave blank or set Pause to control the offline pause key.' },
  forgeMenuKey: { label: 'Forge menu key', kind: 'text', placeholder: 'Insert' },
  muteInBackground: {
    label: 'Mute when in background',
    kind: 'toggle',
    help: 'Mute game audio while its window is not focused.',
  },
  volume: { label: 'Master volume (%)', kind: 'number', min: 0, max: 100, help: 'Host audio volume, independent of the game audio settings.' },
  audioOutput: { label: 'Audio output', kind: 'select', options: ['Stereo', '5.1'] },
  audioDevice: { label: 'Audio device', kind: 'text', placeholder: 'System default', help: 'Leave blank to use the system default playback device.' },
  chatKey: {
    label: 'Chat key',
    kind: 'chatKey',
    help: 'Click, then press one keyboard key. Press Delete to clear; Escape cancels.',
  },
  discordRichPresence: { label: 'Discord Rich Presence', kind: 'toggle' },
  discordShowHunter: { label: 'Show hunter name and HR', kind: 'toggle' },
  language: {
    label: 'Menu language',
    kind: 'select',
    options: ['English', 'Spanish', 'Chinese', 'Korean'],
  },
  menuTheme: { label: 'Menu theme', kind: 'select', options: ['Gold', 'Blue', 'Hunter'] },
  menuScale: { label: 'Interface scale (%)', kind: 'number', min: 50, max: 200, step: 10 },
  confirmExit: { label: 'Confirm exit', kind: 'toggle' },
  updates: { label: 'Updates', kind: 'select', options: ['Ask', 'Auto', 'Off'] },
  saveLocation: { label: 'Save folder', kind: 'text', placeholder: 'Optional custom save folder', help: 'Leave blank to use the default save folder.' },
  saveBackups: { label: 'Save backups', kind: 'toggle', help: 'Create a timestamped copy of save data each time the game saves.' },
  saveBackupsKept: { label: 'Backups kept', kind: 'number', min: 1, max: 100, step: 1 },
  backupLocation: { label: 'Backup folder', kind: 'text', placeholder: 'Optional custom backup folder' },
  mouseSensitivity: {
    label: 'Mouse sensitivity',
    kind: 'preset',
    options: ['0.5', '0.75', '1.0', '1.25', '1.5', '2.0', '3.0'],
    customType: 'number',
    min: 0.1,
    max: 10,
    step: 0.05,
    help: 'In a hunt, mouse movement directly turns the camera; elsewhere it controls the right stick. Click in the game window to capture the mouse.',
  },
  mouseSensitivityY: { label: 'Vertical mouse sensitivity', kind: 'number', min: 0.1, max: 10, step: 0.05 },
  mouseInvertY: { label: 'Invert mouse Y', kind: 'toggle' },
  mouseSmoothing: { label: 'Mouse camera smoothing', kind: 'number', min: 0, max: 1, step: 0.05 },
  mouseCapture: { label: 'Mouse capture', kind: 'select', options: ['Click', 'Hunt'] },
  menuMouse: { label: 'Mouse menu navigation', kind: 'toggle', help: 'Use the pointer to select and activate settings in game menus.' },
  mouseInput: { label: 'Mouse input', kind: 'toggle', help: 'Disable the mouse entirely when controller-only input is preferred.' },
  hubServer: {
    label: 'Hub server address',
    kind: 'text',
    placeholder: 'host.name or host:port',
    maxLength: 255,
    help: 'Leave blank to use the default server, or enter Off to disable internet hubs.',
  },
  matchmakingKey: {
    label: 'Matchmaking key',
    kind: 'text',
    maxLength: 63,
    help: 'Players using a different key will not see your hubs. Leave blank for public hubs.',
  },
  port: { label: 'Multiplayer port', kind: 'number', min: 1, max: 65535 },
  join: { label: 'Remote hosts', kind: 'text', help: 'Comma-separated addresses of players to join.' },
  syncSmallMonsters: { label: 'Synchronize small monsters', kind: 'toggle', help: 'Keep small monster state synchronized in multiplayer.' },
  lagCompensation: { label: 'Lag compensation', kind: 'toggle', help: 'Use the hunter’s real hit timing when the monster was seen by a different client.' },
  shareUrgentCredit: { label: 'Share Urgent quest credit', kind: 'toggle', help: 'Clearing another hunter’s Urgent quest also counts for you if you have unlocked it. Only your own save is changed.' },
  shareDeviantCredit: { label: 'Share Deviant quest credit', kind: 'toggle', help: 'Clearing another hunter’s Deviant quest also counts for you if you have unlocked it.' },
  directConnection: { label: 'Direct peer connection', kind: 'toggle', help: 'Let internet hub players connect directly when their routers allow it.' },
  autokickCheaters: { label: 'Auto-kick suspected cheaters', kind: 'toggle', help: 'Experimental public-hub protection against gameplay-altering mods.' },
  friendRequests: { label: 'Accept friend requests', kind: 'toggle' },
  friendOnlineNotices: { label: 'Friend online notices', kind: 'toggle' },
  friendHubNotices: { label: 'Friend hub notices', kind: 'toggle' },
  friendStatus: { label: 'Friend status', kind: 'select', options: ['Online', 'DoNotDisturb', 'Offline'] },
  ryuServers: { label: 'Ryujinx servers', kind: 'text', placeholder: 'host:port, host2', help: 'Comma-separated Ryujinx LDN servers to search for crossplay hubs.' },
  ryuHost: { label: 'Ryujinx host', kind: 'text', placeholder: 'host or host:port', help: 'Use this to host a lobby on a Ryujinx server for crossplay.' },
  ryuPassphrase: { label: 'Ryujinx passphrase', kind: 'text', placeholder: 'private group key', help: 'Optional passphrase for private Ryujinx crossplay lobbies.' },
  ryuServe: { label: 'Run Ryujinx server', kind: 'toggle', help: 'Host a local Ryujinx LDN server while local play is open.' },
  ryuServePort: { label: 'Ryujinx server port', kind: 'number', min: 1, max: 65535, help: 'Port for the local Ryujinx server.' },
  roomServer: { label: 'Room server', kind: 'text', placeholder: 'host or host:port', help: 'Suyu-family room to join for crossplay.' },
  roomPassword: { label: 'Room password', kind: 'text', help: 'Password for the room server connection.' },
  roomName: { label: 'Room name', kind: 'text', help: 'Nickname shown in the room.' },
  roomHost: { label: 'Host in room', kind: 'toggle', help: 'Place a hub you create into the room so emulator players can join it.' },
  roomServe: { label: 'Run room server', kind: 'toggle', help: 'Host a local emulator room while local play is open.' },
  roomServePort: { label: 'Room server port', kind: 'number', min: 1, max: 65535, help: 'Port for the local room server.' },
  villageQuestsInHub: { label: 'Village quests at the Hub', kind: 'toggle' },
  hubHp: { label: 'Village quest HP multiplier', kind: 'number', min: 0.05, max: 20, step: 0.05 },
  holdASend: { label: 'Hold A to send rewards', kind: 'toggle', help: 'Rapidly send reward, trader, and Meownster items when holding A.' },
  bonusContent: { label: 'Copy bonus content', kind: 'toggle', help: 'Copy bonus content from a donor save.' },
  hp1: { label: '1 hunter', kind: 'number', min: 0.05, max: 20, step: 0.05 },
  hp2: { label: '2 hunters', kind: 'number', min: 0.05, max: 20, step: 0.05 },
  hp3: { label: '3 hunters', kind: 'number', min: 0.05, max: 20, step: 0.05 },
  hp4: { label: '4 hunters', kind: 'number', min: 0.05, max: 20, step: 0.05 },
  quests: { label: 'Per-quest HP multipliers', kind: 'quests', help: 'One multiplier or four comma-separated player-count values per quest. Example: Quest123 = 1.0, 1.2, 1.5, 2.0' },
  secondDisplay: { label: 'Enable dual screen', kind: 'toggle', help: 'Enable MHXX-style dual screen support for compatible HUD elements.' },
};
const elements = Object.fromEntries([
  'home-screen', 'settings-screen', 'mods-screen', 'settings-nav', 'category-title',
  'field-grid', 'settings-form', 'form-error', 'unsaved-indicator', 'toast', 'build-status',
  'build-status-text', 'reset-button', 'save-button', 'save-play-button',
  'mods-list', 'mods-search', 'mods-count', 'mod-detail-panel',
].map((id) => [id, document.getElementById(id)]));

let settings = null;
let actionsProfile = null;
const actionUi = { device: 'pad', layout: 'simple', context: 'hunt', weapon: '' };
let activeCategory = 'display';
let isDirty = false;
let toastTimer = null;
let activeActionCapture = null;
let capturedActionMouseTarget = null;
let mods = [];
let selectedMod = null;
let selectedModFiles = [];
let selectedModDescription = '';
let selectedModImages = [];

function makeElement(tag, className, text) {
  const element = document.createElement(tag);
  if (className) element.className = className;
  if (text !== undefined) element.textContent = text;
  return element;
}

function showToast(message, isError = false) {
  clearTimeout(toastTimer);
  elements.toast.textContent = message;
  elements.toast.classList.toggle('error', isError);
  elements.toast.classList.add('visible');
  toastTimer = setTimeout(() => elements.toast.classList.remove('visible'), 3400);
}

function errorMessage(error) {
  return typeof error === 'string' ? error : error?.message || String(error);
}

function confirmAction(title, message, actionLabel) {
  return new Promise((resolve) => {
    const dialog = document.getElementById('confirm-dialog');
    const accept = document.getElementById('confirm-accept');
    const cancel = document.getElementById('confirm-cancel');
    document.getElementById('confirm-title').textContent = title;
    document.getElementById('confirm-copy').textContent = message;
    accept.textContent = actionLabel;
    dialog.hidden = false;
    accept.focus();

    const finish = (accepted) => {
      dialog.hidden = true;
      accept.removeEventListener('click', onAccept);
      cancel.removeEventListener('click', onCancel);
      resolve(accepted);
    };
    const onAccept = () => finish(true);
    const onCancel = () => finish(false);
    accept.addEventListener('click', onAccept);
    cancel.addEventListener('click', onCancel);
  });
}

function setDirty(value) {
  isDirty = value;
  elements['unsaved-indicator'].hidden = !value;
}

function createNav() {
  for (const category of categories) {
    const button = makeElement('button', 'nav-item');
    button.type = 'button';
    button.dataset.category = category.id;
    button.append(
      makeElement('span', 'nav-icon', category.icon),
      makeElement('span', '', category.title),
    );
    button.addEventListener('click', () => {
      readVisibleFields();
      renderCategory(category.id);
    });
    elements['settings-nav'].append(button);
  }
}

function createField(id) {
  const info = fieldInfo[id];
  const label = makeElement('label', `field-card${id === 'quests' ? ' wide' : ''}`);
  label.htmlFor = `setting-${id}`;
  label.append(makeElement('span', 'field-label', info.label));
  let control;
  if (info.kind === 'select' || info.kind === 'toggle') {
    control = makeElement('select', 'field-control');
    const choices = info.kind === 'toggle' ? ['On', 'Off'] : info.options;
    for (const choice of choices) {
      if (typeof choice === 'string') {
        control.add(new Option(choice, choice));
      } else {
        control.add(new Option(choice.label, choice.value));
      }
    }
  } else if (info.kind === 'preset') {
    control = makeElement('div', 'preset-control');
    control.dataset.controlKind = 'preset';
    const select = makeElement('select', 'field-control');
    select.id = `setting-${id}`;
    for (const choice of info.options) select.add(new Option(choice, choice));
    select.add(new Option('Custom…', '__custom__'));
    const custom = makeElement('input', 'field-control');
    custom.type = info.customType;
    custom.placeholder = info.placeholder ?? 'Enter a value';
    if (info.min !== undefined) {
      custom.min = String(info.min);
      custom.max = String(info.max);
      custom.step = String(info.step ?? 1);
      if (info.customType === 'number') custom.inputMode = 'decimal';
    }
    custom.hidden = true;
    select.addEventListener('change', () => {
      custom.hidden = select.value !== '__custom__';
      control.classList.toggle('custom-active', !custom.hidden);
    });
    control.append(select, custom);
  } else if (info.kind === 'quests') {
    control = makeElement('textarea', 'field-control');
    control.spellcheck = false;
    control.placeholder = 'Quest123 = 1.0\nQuest456 = 1, 1.2, 1.5, 2';
  } else {
    control = makeElement('input', 'field-control');
    control.type = info.kind === 'number' ? 'number' : 'text';
    if (info.placeholder) control.placeholder = info.placeholder;
    if (info.maxLength !== undefined) control.maxLength = info.maxLength;
    if (info.kind === 'number') {
      control.min = String(info.min);
      control.max = String(info.max);
      control.step = String(info.step ?? 1);
      control.inputMode = 'decimal';
    }
  }
  if (info.kind !== 'preset') control.id = `setting-${id}`;
  control.dataset.setting = id;
  control.addEventListener('input', () => setDirty(true));
  control.addEventListener('change', () => setDirty(true));
  label.append(control);
  if (info.suffix || info.min !== undefined) {
    const range = info.suffix
      ? `${info.min}–${info.max} ${info.suffix}`
      : `${info.min}–${info.max}`;
    label.append(makeElement('span', 'field-help', info.help ?? range));
  } else if (info.help) {
    label.append(makeElement('span', 'field-help', info.help));
  }
  return label;
}

function createControlIsland(title, fieldIds, groups = null) {
  const island = makeElement('section', 'control-island');
  island.append(makeElement('h3', 'control-island-title', title));
  if (groups) {
    for (const group of groups) {
      const subsection = makeElement('div', 'control-subsection');
      subsection.append(makeElement('h4', 'control-subsection-title', group.title));
      const grid = makeElement('div', 'control-island-grid');
      for (const id of group.fields) grid.append(createField(id));
      subsection.append(grid);
      island.append(subsection);
    }
  } else {
    const grid = makeElement('div', 'control-island-grid');
    for (const id of fieldIds) grid.append(createField(id));
    island.append(grid);
  }
  return island;
}

function actionButton(label, active, onClick) {
  const button = makeElement('button', `action-mode-button${active ? ' active' : ''}`, label);
  button.type = 'button';
  button.setAttribute('aria-pressed', String(active));
  button.addEventListener('click', onClick);
  return button;
}

function actionSegment(title, choices, selected, onSelect) {
  const segment = makeElement('div', 'actions-segment');
  segment.setAttribute('role', 'group');
  segment.setAttribute('aria-label', title);
  for (const [value, label] of choices) {
    segment.append(actionButton(label, value === selected, () => onSelect(value)));
  }
  return segment;
}

function actionToggle(label, key, help) {
  const control = makeElement('label', 'action-toggle');
  const input = document.createElement('input');
  input.type = 'checkbox';
  input.checked = actionsProfile.options[key];
  input.addEventListener('change', () => {
    actionsProfile.options[key] = input.checked;
    setDirty(true);
  });
  const copy = makeElement('span', 'action-toggle-copy');
  copy.append(makeElement('strong', '', label));
  if (help) copy.append(makeElement('small', '', help));
  control.append(input, copy);
  return control;
}

function actionSelect(label, value, choices, onChange) {
  const field = makeElement('label', 'field-card action-option-field');
  field.append(makeElement('span', 'field-label', label));
  const select = makeElement('select', 'field-control');
  for (const [choice, title] of choices) select.add(new Option(title, choice));
  select.value = value;
  select.addEventListener('change', () => onChange(select.value));
  field.append(select);
  return field;
}

function finishActionCapture(token) {
  if (!activeActionCapture) return;
  const capture = activeActionCapture;
  activeActionCapture = null;
  capture.button.textContent = 'CAPTURE';
  capture.button.classList.remove('listening');
  if (!token) return;
  capture.mode.value = 'custom';
  capture.value.hidden = false;
  capture.value.value = token;
  setEditedActionBinding(capture.action, capture.row, 'custom', token);
}

function startActionCapture(action, row, mode, value, button) {
  if (activeActionCapture?.button === button) {
    finishActionCapture(null);
    return;
  }
  if (activeActionCapture) finishActionCapture(null);
  activeActionCapture = { action, row, mode, value, button };
  button.textContent = 'PRESS INPUT…';
  button.classList.add('listening');
  requestAnimationFrame(pollGamepadCapture);
}

function keyTokenFromEvent(event) {
  if (/^Key[A-Z]$/.test(event.code)) return `key:${event.code.slice(3).toLowerCase()}`;
  if (/^Digit[0-9]$/.test(event.code)) return `key:${event.code.slice(5)}`;
  if (/^F([1-9]|1[0-2])$/.test(event.code)) return `key:${event.code}`;
  if (/^Numpad[0-9]$/.test(event.code)) return `key:Keypad ${event.code.slice(6)}`;
  const names = {
    ArrowUp: 'Up', ArrowDown: 'Down', ArrowLeft: 'Left', ArrowRight: 'Right',
    Enter: 'Return', NumpadEnter: 'Keypad Enter', Space: 'Space', Tab: 'Tab',
    Backspace: 'Backspace', ShiftLeft: 'Left Shift', ShiftRight: 'Right Shift',
    ControlLeft: 'Left Ctrl', ControlRight: 'Right Ctrl', AltLeft: 'Left Alt', AltRight: 'Right Alt',
    CapsLock: 'CapsLock', Home: 'Home', End: 'End', PageUp: 'PageUp', PageDown: 'PageDown',
    Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']', Backslash: '\\',
    Semicolon: 'Semicolon', Quote: "'", Backquote: '`', Comma: 'Comma', Period: '.', Slash: '/',
    NumpadAdd: 'Keypad +', NumpadSubtract: 'Keypad -', NumpadMultiply: 'Keypad *',
    NumpadDivide: 'Keypad /', NumpadDecimal: 'Keypad .',
  };
  return names[event.code] ? `key:${names[event.code]}` : null;
}

function captureActionKey(event) {
  if (!activeActionCapture) return;
  event.preventDefault();
  event.stopImmediatePropagation();
  if (event.code === 'Escape') {
    finishActionCapture(null);
    return;
  }
  const token = keyTokenFromEvent(event);
  if (token) finishActionCapture(token);
  else showToast('That key is not supported by the game input parser.', true);
}

function captureActionMouse(event) {
  if (!activeActionCapture) return;
  if (event.target.closest?.('.action-binding-capture')) {
    event.preventDefault();
    event.stopImmediatePropagation();
    capturedActionMouseTarget = event.target;
    finishActionCapture(null);
    return;
  }
  const names = ['left', 'middle', 'right', 'x1', 'x2'];
  const name = names[event.button];
  if (!name) return;
  event.preventDefault();
  event.stopImmediatePropagation();
  capturedActionMouseTarget = event.target;
  finishActionCapture(`mouse:${name}`);
}

function blockCapturedActionClick(event) {
  if (!capturedActionMouseTarget) return;
  if (event.target === capturedActionMouseTarget || capturedActionMouseTarget.contains(event.target)) {
    capturedActionMouseTarget = null;
    event.preventDefault();
    event.stopImmediatePropagation();
  }
}

function captureActionWheel(event) {
  if (!activeActionCapture || event.deltaY === 0) return;
  event.preventDefault();
  event.stopImmediatePropagation();
  finishActionCapture(`mouse:${event.deltaY < 0 ? 'wheelup' : 'wheeldown'}`);
}

const gamepadTokens = [
  'south', 'east', 'west', 'north', 'lshoulder', 'rshoulder', 'ltrigger', 'rtrigger',
  'back', 'start', 'lstick', 'rstick', 'dpup', 'dpdown', 'dpleft', 'dpright',
];

function pollGamepadCapture() {
  if (!activeActionCapture) return;
  for (const gamepad of navigator.getGamepads?.() ?? []) {
    if (!gamepad || gamepad.mapping !== 'standard') continue;
    for (let index = 0; index < gamepadTokens.length; index++) {
      const button = gamepad.buttons[index];
      if (button?.pressed || (index === 6 || index === 7) && button?.value > 0.65) {
        finishActionCapture(`pad:${gamepadTokens[index]}`);
        return;
      }
    }
  }
  requestAnimationFrame(pollGamepadCapture);
}

function setEditedActionBinding(action, row, mode, value) {
  let binding;
  if (mode === 'none') binding = 'None';
  else if (mode === 'custom') binding = value.trim();
  const apply = actionUi.layout === 'simple'
    ? () => setSimpleRowBinding(actionsProfile, actionUi.device, row, binding || undefined)
    : () => setActionBinding(actionsProfile, actionUi.device, action, binding || undefined, actionUi.weapon);
  apply();
  setDirty(true);
}

const actionFallbacks = { Crouch: 'Dodge', Interact: 'AttackA', WeaponR: 'Dash' };

function actionBindingSource(device, action, ownBinding) {
  if (ownBinding !== undefined) return '';
  const profile = actionsProfile.devices[device];
  const weaponBindings = actionUi.weapon ? profile.weapons[actionUi.weapon] ?? {} : {};
  if (actionUi.weapon && profile.base[action] !== undefined) {
    return `Using base binding: ${profile.base[action]}`;
  }
  const fallback = actionFallbacks[action];
  if (fallback) {
    const binding = weaponBindings[fallback] ?? profile.base[fallback];
    return binding === undefined ? `Follows ${fallback}'s game default` : `Follows ${fallback}: ${binding}`;
  }
  if (actionUi.weapon) return 'Using the base or game default binding';
  return 'Using the game default binding';
}

function actionBindingRow(action, label, row = { id: action }) {
  const device = actionsProfile.devices[actionUi.device];
  const bindings = actionUi.layout === 'advanced' && actionUi.weapon
    ? device.weapons[actionUi.weapon] ?? {}
    : device.base;
  const ownBinding = bindings[action];
  const linkedOverride = actionUi.layout === 'simple'
    && (row.members ?? []).some((member) => device.base[member] !== undefined);
  const mode = ownBinding === undefined ? 'default' : ownBinding === 'None' ? 'none' : 'custom';
  const rowElement = makeElement('div', `action-binding-row${linkedOverride ? ' has-linked-override' : ''}`);
  const description = makeElement('div', 'action-binding-description');
  description.append(makeElement('strong', '', label));
  if (linkedOverride) description.append(makeElement('small', '', 'Linked actions have separate advanced bindings. Editing this row will merge them.'));
  const sourceHint = actionBindingSource(actionUi.device, action, ownBinding);
  if (sourceHint) description.append(makeElement('small', 'action-binding-source', sourceHint));
  const editor = makeElement('div', 'action-binding-editor');
  const select = makeElement('select', 'field-control action-binding-mode');
  select.add(new Option('Default', 'default'));
  select.add(new Option('Custom binding', 'custom'));
  select.add(new Option('None', 'none'));
  select.value = mode;
  const value = makeElement('input', 'field-control action-binding-value');
  value.type = 'text';
  value.autocomplete = 'off';
  value.spellcheck = false;
  value.placeholder = 'pad:south | key:leftctrl+key:e';
  value.value = mode === 'custom' ? ownBinding : '';
  value.hidden = mode !== 'custom';
  let lastValidBinding = value.value;
  select.addEventListener('change', () => {
    value.hidden = select.value !== 'custom';
    setEditedActionBinding(action, row, select.value, value.value);
    if (select.value === 'custom') lastValidBinding = value.value;
    if (select.value === 'custom') value.focus();
  });
  value.addEventListener('change', () => {
    const binding = value.value.trim();
    if (!validateActionBinding(binding)) {
      showToast('Use runtime binding syntax: pad:button, key:name, mouse:button, + for a chord, | for an alternative.', true);
      value.value = lastValidBinding;
      return;
    }
    if (binding === 'None') {
      select.value = 'none';
      value.hidden = true;
      setEditedActionBinding(action, row, 'none', '');
    } else {
      lastValidBinding = binding;
      setEditedActionBinding(action, row, 'custom', binding);
    }
  });
  const capture = makeElement('button', 'secondary-button action-binding-capture', 'CAPTURE');
  capture.type = 'button';
  capture.title = 'Capture one keyboard, mouse or standard gamepad input';
  capture.addEventListener('click', () => startActionCapture(action, row, select, value, capture));
  editor.append(select, value, capture);
  rowElement.append(description, editor);
  return rowElement;
}

function renderActionsEditor() {
  const root = makeElement('section', 'actions-editor wide');
  const heading = makeElement('div', 'actions-editor-heading');
  heading.append(makeElement('div', 'actions-kicker', 'CONTROL PROFILES'));
  heading.append(makeElement('p', '', 'Rebind hunt, town and menu actions by controller or keyboard/mouse. Default follows the game profile; None intentionally disables an action.'));
  heading.append(makeElement('span', 'field-help', 'Use pad:south, key:space or mouse:left. Join a chord with + and alternatives with |.'));
  root.append(heading);

  const toolbar = makeElement('div', 'actions-toolbar');
  toolbar.append(actionSegment('Input device', [
    ['pad', 'Controller'], ['kbm', 'Keyboard / Mouse'],
  ], actionUi.device, (device) => {
    actionUi.device = device;
    renderCategory('actions');
  }));
  toolbar.append(actionSegment('Editor layout', [
    ['simple', 'Simple'], ['advanced', 'Advanced'],
  ], actionUi.layout, (layout) => {
    actionUi.layout = layout;
    actionsProfile.options.layout = layout === 'simple' ? 'Simple' : 'Advanced';
    setDirty(true);
    renderCategory('actions');
  }));
  root.append(toolbar);

  const options = makeElement('section', 'actions-options');
  options.append(makeElement('h3', 'control-island-title', 'Profile options'));
  const optionGrid = makeElement('div', 'actions-option-grid');
  optionGrid.append(
    actionToggle('Enable game actions', 'enable', 'Activates the action profile.'),
    actionToggle('Manage menus', 'manageMenus', 'Apply action bindings to menus as well as gameplay.'),
    actionToggle('Menu pointer', 'pointer', 'Feed mouse position and clicks into the game menus.'),
    actionToggle('Split Dash / Weapon R', 'splitDashWeaponR', 'Keep sprint and the weapon R-action on separate inputs.'),
    actionToggle('Attack A while sheathed', 'sheathedAttackA', 'Keep Attack A available while the weapon is put away.'),
    actionToggle('Action log', 'log', 'Write sampled action inputs to the game log.'),
    actionSelect('Game actions screen default', actionsProfile.options.scheme, [
      ['Auto', 'Last used device'], ['Controller', 'Controller'], ['Keyboard', 'Keyboard / Mouse'],
    ], (value) => { actionsProfile.options.scheme = value; setDirty(true); }),
  );
  const sharedFrames = makeElement('label', 'field-card action-option-field');
  sharedFrames.append(makeElement('span', 'field-label', 'Shared Interact frames'));
  const framesInput = makeElement('input', 'field-control');
  framesInput.type = 'number';
  framesInput.min = '0';
  framesInput.max = '30';
  framesInput.step = '1';
  framesInput.value = String(actionsProfile.options.sharedInteractFrames);
  framesInput.addEventListener('change', () => {
    const value = Number.parseInt(framesInput.value, 10);
    if (!Number.isInteger(value) || value < 0 || value > 30) {
      framesInput.value = String(actionsProfile.options.sharedInteractFrames);
      showToast('Shared Interact frames must be between 0 and 30.', true);
      return;
    }
    actionsProfile.options.sharedInteractFrames = value;
    setDirty(true);
  });
  sharedFrames.append(framesInput, makeElement('span', 'field-help', 'Frames an input shared by Interact and another hunt action is tried as Interact first.'));
  optionGrid.append(sharedFrames);
  options.append(optionGrid);
  root.append(options);

  const listHeader = makeElement('div', 'actions-list-header');
  listHeader.append(makeElement('h3', 'control-island-title', actionUi.layout === 'simple' ? 'Merged actions' : 'Action bindings'));
  if (actionUi.layout === 'advanced') {
    listHeader.append(actionSegment('Context', [
      ['hunt', 'Hunt'], ['menus', 'Menus'], ['town', 'Town / Hub'],
    ], actionUi.context, (context) => {
      actionUi.context = context;
      if (context !== 'hunt') actionUi.weapon = '';
      renderCategory('actions');
    }));
    if (actionUi.context === 'hunt') {
      const weapon = actionSelect('Weapon override', actionUi.weapon, [
        ['', 'Base bindings'], ...WEAPON_CLASSES.map((name) => [name, name]),
      ], (value) => {
        actionUi.weapon = value;
        renderCategory('actions');
      });
      listHeader.append(weapon);
    }
  }
  root.append(listHeader);

  const rows = makeElement('div', 'actions-list');
  if (actionUi.layout === 'simple') {
    for (const group of ['Hunt and town', 'Menus']) {
      rows.append(makeElement('h4', 'action-group-title', group));
      for (const row of SIMPLE_ROWS.filter((item) => item.group === group)) {
        rows.append(actionBindingRow(row.id, row.label, row));
      }
    }
  } else {
    for (const [id, label] of ACTIONS_BY_CONTEXT[actionUi.context]) rows.append(actionBindingRow(id, label));
  }
  root.append(rows);
  return root;
}

function renderCategory(categoryId) {
  activeCategory = categoryId;
  const category = categories.find((item) => item.id === categoryId);
  elements['category-title'].textContent = category.title;
  for (const item of elements['settings-nav'].querySelectorAll('.nav-item')) {
    const active = item.dataset.category === categoryId;
    item.classList.toggle('active', active);
    item.setAttribute('aria-current', active ? 'page' : 'false');
  }
  const fieldIds = categoryFields[categoryId];
  elements['field-grid'].replaceChildren();
  if (categoryId === 'gameplay') {
    for (const id of fieldIds.slice(0, 3)) elements['field-grid'].append(createField(id));
    const hpGroup = makeElement('div', 'hp-grid wide');
    elements['field-grid'].append(createField('bonusContent'));
    for (const id of fieldIds.slice(4, 8)) hpGroup.append(createField(id));
    elements['field-grid'].append(hpGroup, createField('quests'));
  } else if (categoryId === 'controller') {
    elements['field-grid'].append(createControlIsland('Controller', fieldIds));
  } else if (categoryId === 'actions') {
    elements['field-grid'].append(renderActionsEditor());
  } else if (categoryId === 'keyboardMouse') {
    for (const island of controlIslands) {
      elements['field-grid'].append(createControlIsland(island.title, island.fields, island.groups, island.layout));
    }
  } else {
    for (const id of fieldIds) elements['field-grid'].append(createField(id));
  }
  writeVisibleFields();
}

function writeVisibleFields() {
  if (!settings) return;
  for (const control of elements['field-grid'].querySelectorAll('[data-setting]')) {
    const id = control.dataset.setting;
    if (control.dataset.controlKind === 'preset') {
      const select = control.querySelector('select');
      const custom = control.querySelector('input');
      const value = settings[id] ?? '';
      const hasPreset = fieldInfo[id].options.includes(value);
      select.value = hasPreset ? value : '__custom__';
      custom.value = hasPreset ? '' : value;
      custom.hidden = hasPreset;
      control.classList.toggle('custom-active', !hasPreset);
    } else if (id === 'quests') {
      control.value = settings.quests.map(({ id: questId, value }) => `Quest${questId} = ${value}`).join('\n');
    } else {
      control.value = settings[id] ?? '';
    }
  }
}

function readQuestLines(text) {
  const quests = [];
  for (const line of text.split(/\r?\n/)) {
    if (!line.trim()) continue;
    const match = /^\s*Quest(\d+)\s*=\s*(.*?)\s*$/i.exec(line);
    if (match) quests.push({ id: Number(match[1]), value: match[2] });
    else quests.push({ id: 0, value: line });
  }
  return quests;
}

function readVisibleFields() {
  if (!settings) return;
  for (const control of elements['field-grid'].querySelectorAll('[data-setting]')) {
    const id = control.dataset.setting;
    if (control.dataset.controlKind === 'preset') {
      const select = control.querySelector('select');
      settings[id] = select.value === '__custom__'
        ? control.querySelector('input').value
        : select.value;
    } else if (id === 'quests') {
      settings[id] = readQuestLines(control.value);
    } else {
      settings[id] = control.value;
    }
  }
}

function showSaveError(result) {
  const messages = result.validation ? Object.values(result.validation) : [result.message];
  elements['form-error'].textContent = messages.join(' ');
  elements['form-error'].hidden = false;
}

async function saveCurrentSettings(launchAfterSave = false) {
  readVisibleFields();
  elements['form-error'].hidden = true;
  try {
    const result = await launcher.saveSettings(settings);
    if (!result.ok) {
      showSaveError(result);
      return false;
    }
    await launcher.saveActionsProfile(serializeActionsProfile(actionsProfile));
    setDirty(false);
    showToast('Settings saved to mhgurecomp.ini.');
    if (launchAfterSave) await launchGame();
    return true;
  } catch (error) {
    showToast(errorMessage(error), true);
    return false;
  }
}

async function launchGame() {
  try {
    await launcher.launchGame();
    await launcher.windowAction('close');
  } catch (error) {
    showToast(errorMessage(error), true);
  }
}

function switchScreen(screen) {
  const showSettings = screen === 'settings';
  const showMods = screen === 'mods';
  elements['home-screen'].hidden = screen !== 'home';
  elements['settings-screen'].hidden = !showSettings;
  elements['mods-screen'].hidden = !showMods;
  if (showSettings) {
    Promise.all([launcher.loadSettings(), launcher.getActionsProfile()]).then(([loaded, actionText]) => {
      settings = loaded;
      actionsProfile = parseActionsProfile(actionText);
      actionUi.layout = actionsProfile.options.layout.toLowerCase() === 'advanced' ? 'advanced' : 'simple';
      actionUi.device = actionsProfile.options.scheme === 'Keyboard' ? 'kbm' : 'pad';
      renderCategory(activeCategory);
      setDirty(false);
    }).catch((error) => showToast(errorMessage(error), true));
  }
  if (showMods) loadMods();
}

function renderMods() {
  const query = elements['mods-search'].value.trim().toLocaleLowerCase();
  const visible = mods.filter((mod) => mod.name.toLocaleLowerCase().includes(query));
  elements['mods-count'].textContent = `${visible.length} MODS`;
  elements['mods-list'].replaceChildren();
  if (!visible.length) {
    elements['mods-list'].append(makeElement('p', 'mods-empty', mods.length ? 'No mods match this search.' : 'No mods found.'));
    return;
  }
  for (const mod of visible) {
    const row = makeElement('button', `mod-row${selectedMod?.id === mod.id ? ' active' : ''}`);
    row.type = 'button';
    row.setAttribute('aria-pressed', String(selectedMod?.id === mod.id));
    const title = makeElement('span', 'mod-row-title', mod.name);
    const metadata = makeElement('span', 'mod-row-meta', mod.version || 'GameBanana mod');
    const status = makeElement('span', `mod-status${mod.updateAvailable ? ' update' : mod.installed ? ' installed' : ''}`,
      mod.updateAvailable ? 'UPDATE' : mod.installed ? 'INSTALLED' : '');
    row.append(title, metadata, status);
    row.addEventListener('click', () => selectMod(mod));
    elements['mods-list'].append(row);
  }
}

async function loadMods() {
  const refresh = document.getElementById('mods-refresh-button');
  refresh.disabled = true;
  elements['mods-list'].replaceChildren(makeElement('p', 'mods-empty', 'Loading GameBanana mods…'));
  try {
    mods = await launcher.getMods();
    renderMods();
    if (selectedMod) selectedMod = mods.find((mod) => mod.id === selectedMod.id) ?? null;
    if (selectedMod) renderModDetails();
  } catch (error) {
    elements['mods-list'].replaceChildren(makeElement('p', 'mods-empty error', errorMessage(error)));
  } finally {
    refresh.disabled = false;
  }
}

async function selectMod(mod) {
  selectedMod = mod;
  selectedModFiles = [];
  selectedModDescription = '';
  selectedModImages = [];
  renderMods();
  elements['mod-detail-panel'].replaceChildren(makeElement('div', 'mod-detail-empty', 'Loading mod details…'));
  try {
    const details = await launcher.getModDetails(mod.id);
    selectedModFiles = details.files;
    selectedModDescription = details.descriptionHtml;
    selectedModImages = details.images;
    renderModDetails();
  } catch (error) {
    elements['mod-detail-panel'].replaceChildren(makeElement('p', 'mods-empty error', errorMessage(error)));
  }
}

function renderModDetails() {
  if (!selectedMod) return;
  const panel = elements['mod-detail-panel'];
  panel.replaceChildren();
  const heading = makeElement('div', 'mod-detail-heading');
  heading.append(makeElement('span', 'detail-kicker', selectedMod.installed ? 'INSTALLED MOD' : 'GAMEBANANA MOD'));
  heading.append(makeElement('h2', '', selectedMod.name));
  const version = makeElement('p', 'detail-version', selectedMod.version ? `Version ${selectedMod.version}` : 'Available downloads');
  heading.append(version);
  panel.append(heading);

  if (selectedModImages.length) {
    const gallery = makeElement('div', 'mod-gallery');
    for (const preview of selectedModImages) {
      const image = document.createElement('img');
      image.className = 'mod-preview';
      image.src = preview.url;
      image.alt = preview.alt;
      image.loading = 'lazy';
      image.referrerPolicy = 'no-referrer';
      gallery.append(image);
    }
    panel.append(gallery);
  }

  const descriptionText = modDescriptionText(selectedModDescription);
  if (descriptionText) {
    const description = makeElement('section', 'mod-description');
    description.append(makeElement('h3', '', 'DESCRIPTION'));
    description.append(makeElement('p', '', descriptionText));
    panel.append(description);
  }

  const fileHeading = makeElement('div', 'mod-files-heading');
  fileHeading.append(makeElement('h3', '', 'DOWNLOAD FILES'));
  fileHeading.append(makeElement('span', '', `${selectedModFiles.length} FILES`));
  panel.append(fileHeading);
  const files = makeElement('div', 'mod-files');
  selectedModFiles.forEach((file, index) => {
    const label = makeElement('label', 'mod-file');
    const checkbox = document.createElement('input');
    checkbox.type = 'checkbox';
    checkbox.name = 'mod-file';
    checkbox.value = file.id;
    checkbox.checked = index === selectedModFiles.length - 1;
    const description = makeElement('span', 'mod-file-copy');
    description.append(makeElement('strong', '', file.name));
    description.append(makeElement('small', '', [file.version, formatFileSize(file.size)].filter(Boolean).join(' · ')));
    label.append(checkbox, description);
    files.append(label);
  });
  panel.append(files);
  const actions = makeElement('div', 'mod-detail-actions');
  if (!selectedMod.installed || selectedMod.updateAvailable) {
    const install = makeElement('button', 'primary-button', selectedMod.updateAvailable ? 'INSTALL UPDATE' : 'INSTALL SELECTED');
    install.type = 'button';
    install.addEventListener('click', async () => {
      const fileIds = [...files.querySelectorAll('input:checked')].map((input) => input.value);
      if (!fileIds.length) { showToast('Select at least one download file.', true); return; }
      install.disabled = true;
      install.textContent = 'INSTALLING…';
      try {
        await launcher.installMod(selectedMod.id, fileIds);
        const installedModId = selectedMod.id;
        showToast(`${selectedMod.name} installed in mods/.`);
        await loadMods();
        selectedMod = mods.find((mod) => mod.id === installedModId) ?? null;
        if (selectedMod) await selectMod(selectedMod);
      } catch (error) {
        showToast(errorMessage(error), true);
        install.disabled = false;
        install.textContent = 'TRY AGAIN';
      }
    });
    actions.append(install);
  }
  if (selectedMod.installed) {
    const remove = makeElement('button', 'danger-button', 'REMOVE MOD');
    remove.type = 'button';
    remove.addEventListener('click', async () => {
      const mod = selectedMod;
      if (!await confirmAction('Remove mod?', `Remove ${mod.name} from the launcher's mods folder?`, 'REMOVE')) return;
      remove.disabled = true;
      remove.textContent = 'REMOVING…';
      try {
        await launcher.removeMod(mod.id);
        showToast(`${mod.name} removed from mods/.`);
        await loadMods();
        selectedMod = mods.find((item) => item.id === mod.id) ?? null;
        if (selectedMod) await selectMod(selectedMod);
      } catch (error) {
        showToast(errorMessage(error), true);
        remove.disabled = false;
        remove.textContent = 'TRY AGAIN';
      }
    });
    actions.append(remove);
  }
  panel.append(actions);
}

function modDescriptionText(markup) {
  const parsed = new DOMParser().parseFromString(markup, 'text/html');
  parsed.querySelectorAll('script, style, iframe, object').forEach((element) => element.remove());
  return (parsed.body.innerText || parsed.body.textContent || '').replace(/\n{3,}/g, '\n\n').trim();
}

function formatFileSize(bytes) {
  if (!bytes) return '';
  return bytes >= 1024 * 1024 ? `${(bytes / (1024 * 1024)).toFixed(1)} MB` : `${Math.ceil(bytes / 1024)} KB`;
}

function applyTheme(theme) {
  document.documentElement.dataset.theme = theme;
}

function setupActions() {
  document.getElementById('play-button').addEventListener('click', launchGame);
  document.getElementById('mods-button').addEventListener('click', () => switchScreen('mods'));
  document.getElementById('settings-button').addEventListener('click', () => switchScreen('settings'));
  document.getElementById('exit-button').addEventListener('click', () => launcher.windowAction('close'));
  document.getElementById('back-button').addEventListener('click', async () => {
    if (isDirty && !await confirmAction('Leave settings?', 'Your changes have not been saved.', 'LEAVE')) return;
    switchScreen('home');
  });
  document.getElementById('mods-back-button').addEventListener('click', () => switchScreen('home'));
  document.getElementById('mods-refresh-button').addEventListener('click', loadMods);
  elements['mods-search'].addEventListener('input', renderMods);
  document.getElementById('open-ini-button').addEventListener('click', async () => {
    try {
      await launcher.openIni();
    } catch (error) {
      showToast(errorMessage(error), true);
    }
  });
  document.getElementById('settings-form').addEventListener('submit', (event) => event.preventDefault());
  document.addEventListener('keydown', captureActionKey, true);
  document.addEventListener('mousedown', captureActionMouse, true);
  document.addEventListener('wheel', captureActionWheel, { passive: false, capture: true });
  document.addEventListener('click', blockCapturedActionClick, true);
  document.addEventListener('mouseup', () => setTimeout(() => { capturedActionMouseTarget = null; }, 0), true);
  elements['field-grid'].addEventListener('input', () => {
    elements['form-error'].hidden = true;
  });
  elements['save-button'].addEventListener('click', () => saveCurrentSettings());
  elements['save-play-button'].addEventListener('click', () => saveCurrentSettings(true));
  elements['reset-button'].addEventListener('click', async () => {
    if (!await confirmAction('Restore defaults?', 'All launcher settings will return to their default values.', 'RESTORE')) return;
    launcher.getDefaults().then((defaults) => {
      settings = defaults;
      actionsProfile = parseActionsProfile(DEFAULT_ACTIONS_INI);
      actionUi.layout = 'simple';
      actionUi.device = 'pad';
      actionUi.context = 'hunt';
      actionUi.weapon = '';
      renderCategory(activeCategory);
      setDirty(true);
    }).catch((error) => showToast(errorMessage(error), true));
  });
  for (const button of document.querySelectorAll('[data-window-action]')) {
    button.addEventListener('click', () => launcher.windowAction(button.dataset.windowAction));
  }
  document.querySelector('.titlebar').addEventListener('mousedown', (event) => {
    if (hasTauriRuntime && event.button === 0 && !event.target.closest('.window-action')) currentWindow.startDragging();
  });
}

async function initialize() {
  createNav();
  setupActions();
  try {
    const state = await launcher.getAppState();
    const themePreference = window.matchMedia('(prefers-color-scheme: light)');
    applyTheme(themePreference.matches ? 'light' : 'dark');
    themePreference.addEventListener('change', (event) => applyTheme(event.matches ? 'light' : 'dark'));
    document.documentElement.dataset.background = state.background;
    const status = document.querySelector('.build-status');
    if (!state.gameExists) {
      status.classList.add('missing');
      status.hidden = false;
      elements['build-status-text'].textContent = 'GAME FILES NOT FOUND';
      document.getElementById('play-button').title = 'mhgurecomp.exe must be next to the launcher.';
    } else {
      elements['build-status-text'].textContent = 'GAME FILES READY';
    }
  } catch (error) {
    showToast(errorMessage(error), true);
  }
}

initialize();
