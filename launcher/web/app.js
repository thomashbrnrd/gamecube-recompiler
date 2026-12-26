// The menu. In the app, main.cpp answers host(); opened in a browser, a few made-up games take its place.
import { createSound } from './sound.js';

const $ = selector => document.querySelector(selector);
const app = window.webkit?.messageHandlers?.mako ?? window.chrome?.webview; // macOS, Windows
const mac = navigator.platform.startsWith('Mac');
const host = (...words) => (app ? app.postMessage(words.join(' ')) : demo(...words));

const columns = 4,
  rows = 3,
  perPage = columns * rows;
const state = { games: null, settings: {}, controllers: [], joined: -1, page: 0, playing: null };

function element(tag, properties = {}, ...children) {
  const made = Object.assign(document.createElement(tag), properties);
  made.append(...children);
  return made;
}

// ---- Music and sounds. A page opened in a browser stays silent until a click or a key: the browser asks for it.

const context = new AudioContext();
const sound = createSound(context);
const soundChoices = ['Music and effects', 'Effects only', 'Off'];
const soundChoice = () => state.settings.sound ?? soundChoices[0];

function play(effect) {
  if (soundChoice() !== 'Off' && context.state === 'running') sound.effect(effect);
}

function tendMusic() {
  const heard = soundChoice() === soundChoices[0] && !state.playing && document.hasFocus();
  sound.fade(heard ? 0.8 : 0, heard ? 3 : 0.6);
  if (heard && context.state === 'running') sound.compose(context.currentTime + 2);
}

// ---- Games

function describe(game) {
  let title = game.title.replace(/\s+/g, ' ').trim();
  // The file's name, without "(Europe)" and the like, unless it is only an ID
  if (!title) title = game.file.startsWith(game.id) ? game.header : game.file.replace(/\s*[([].*/, '').replaceAll(' - ', ': ');
  if (game.banner) {
    const bytes = Uint8ClampedArray.from(atob(game.banner), c => c.charCodeAt(0));
    const canvas = element('canvas', { width: 96, height: 32 });
    canvas.getContext('2d').putImageData(new ImageData(bytes, 96, 32), 0, 0);
    game.banner = canvas.toDataURL();
    const average = channel => bytes.reduce((sum, value, i) => (i % 4 === channel ? sum + value : sum), 0) / (96 * 32);
    game.tint = `rgb(${[0, 1, 2].map(average)})`;
  } else {
    // a colour of its own, the same at each launch
    game.tint = `hsl(${[...game.id].reduce((sum, c) => (sum * 31 + c.charCodeAt()) % 360, 7)} 40% 42%)`;
  }
  return Object.assign(game, { names: [game.file, title, game.header], title });
}

function picture(game) {
  const box = element('div', { className: 'picture' });
  if (game.cover !== null) {
    const cover = element('div', { className: 'cover' });
    cover.style.setProperty('--image', `url(art/${game.id}-cover.png)`);
    cover.style.setProperty('--part', `${game.cover}%`);
    box.append(cover);
  } else {
    box.style.background = `linear-gradient(color-mix(in srgb, ${game.tint}, #fff 18%), color-mix(in srgb, ${game.tint}, #000 40%))`;
  }
  if (game.logo) box.append(element('img', { className: 'logo', src: `art/${game.id}-logo.png`, alt: '' }));
  else if (game.banner) box.append(element('img', { className: 'banner', src: game.banner, alt: '' }));
  else box.append(element('div', { className: 'name', textContent: game.title }));
  const engine = element('span', { className: `engine ${game.native ? 'native' : ''}`, textContent: game.native ? 'Native' : 'Dolphin' });
  engine.insertAdjacentHTML('afterbegin', '<svg aria-hidden="true"><use href="#bolt"/></svg>');
  box.append(engine);
  return box;
}

function tile(game) {
  const made = element(
    'button',
    { className: 'tile', ariaLabel: `${game.title}, ${game.native ? 'native' : 'with Dolphin'}`, onclick: () => open(game) },
    picture(game),
  );
  made.dataset.id = game.id;
  return made;
}

function drawGrid() {
  const add = element('button', { className: 'tile add', onclick: () => host('add-folder') });
  add.append(
    ...(state.games
      ? [element('b', { textContent: '+' }), state.games.length ? 'Add games' : 'Choose the folder with your games']
      : ['Looking for games…']),
  );
  const tiles = [...(state.games ?? []).map(tile), add];
  const at = Math.max(0, all().indexOf(lastTile));
  const pages = [];
  for (let i = 0; i < tiles.length; i += perPage) {
    const slots = tiles.slice(i, i + perPage);
    while (slots.length < perPage) slots.push(element('div', { className: 'tile' }));
    pages.push(element('div', { className: 'page' }, ...slots));
  }
  $('#pages').replaceChildren(...pages);
  lastTile = all()[Math.min(at, tiles.length - 1)];
  showPage(Math.min(state.page, pages.length - 1));
  if (screen() === $('#menu') && !document.activeElement.matches('.round')) focusOn(lastTile);
}

function showPage(page) {
  const pages = [...$('#pages').children];
  state.page = page;
  $('#pages').style.transform = `translateX(${-100 * page}%)`;
  for (const [i, other] of pages.entries()) other.inert = i !== page;
  $('#previous').hidden = page === 0;
  $('#next').hidden = page === pages.length - 1;
}

// ---- Pictures: covers from GameTDB, by disc ID, and logos from libretro-thumbnails, by name. The app keeps them.

const saving = new Map();
const save = (name, address) =>
  new Promise(done => {
    saving.set(name, done);
    host('save-picture', name, address);
  });

const simplified = name =>
  name
    .replace(/\s*[([].*|\.png$/g, '')
    .normalize('NFD')
    .replace(/\p{M}/gu, '')
    .toLowerCase()
    .split(/[^\p{L}\p{N}]+/u)
    .filter(word => word !== 'the')
    .join('');

async function findLogos(wii) {
  const repository = `libretro-thumbnails/Nintendo_-_${wii ? 'Wii' : 'GameCube'}`;
  const list = await (await fetch(`https://api.github.com/repos/${repository}/git/trees/master:Named_Logos`)).json();
  const files = Map.groupBy(
    list.tree.map(file => file.path),
    simplified,
  );
  const address = file => `https://raw.githubusercontent.com/${repository}/master/Named_Logos/${encodeURIComponent(file)}`;
  return async game => {
    const found = game.names.map(name => files.get(simplified(name))).find(Boolean);
    if (!found) return false;
    const region = { E: 'USA', J: 'Japan' }[game.id[3]] ?? 'Europe';
    const file = found.find(name => name.includes(region)) ?? found[0];
    if ((await save(`${game.id}-logo.png`, address(file))) !== false) return true;
    const link = await (await fetch(address(file))).text(); // the name of another file of the folder
    return link.length < 200 && (await save(`${game.id}-logo.png`, address(link))) !== false;
  };
}

async function findCover(game) {
  for (const language of { E: ['US'], J: ['JA'] }[game.id[3]] ?? ['EN', 'FR', 'DE', 'ES', 'IT']) {
    const part = await save(`${game.id}-cover.png`, `https://art.gametdb.com/wii/coverfullHQ/${language}/${game.id}.png`);
    if (part !== false) return part;
  }
  return null;
}

/// Without a connection, or for a game nobody knows, nothing changes.
function fetchPictures(games) {
  const keep = (game, kind) => value => {
    if (!value) return;
    game[kind] = value;
    if (state.games?.includes(game)) tileOf(game).replaceChildren(picture(game));
  };
  for (const wii of [false, true]) {
    const ofConsole = games.filter(game => game.wii === wii);
    for (const game of ofConsole.filter(game => game.cover === null)) findCover(game).then(keep(game, 'cover'));
    const without = ofConsole.filter(game => !game.logo);
    if (!without.length) continue;
    const logos = findLogos(wii);
    for (const game of without) logos.then(find => find(game)).then(keep(game, 'logo'), () => {});
  }
}

// ---- Screens. The one in front has the focus; the focus is what the controller moves.

const screens = ['#problem', '#running', '#settings', '#controllers', '#game', '#menu'].map($); // from front to back
const screen = () => screens.find(s => !s.hidden);
const keepFrontOnly = () => {
  for (const other of screens) other.inert = other !== screen();
};
const all = () => [...document.querySelectorAll('button.tile')];
const tileOf = game => all().find(tile => tile.dataset.id === game.id);
let lastTile;

function focusOn(target) {
  if (target?.matches('.tile')) {
    lastTile = target;
    const page = [...$('#pages').children].indexOf(target.parentElement);
    if (page !== state.page) {
      play('page');
      showPage(page);
    }
  }
  target?.focus({ preventScroll: true });
}

function show(id, ...content) {
  $(id).replaceChildren(...content);
  $(id).hidden = false;
  keepFrontOnly();
  focusOn($(id).querySelector('[autofocus]') ?? $(id).querySelector('button'));
}

function hide(id) {
  play('back');
  const back = $(`${id}-button`) ?? lastTile;
  $(id).hidden = true;
  const front = screen();
  keepFrontOnly();
  focusOn(front === $('#menu') ? back : (front.querySelector('[autofocus]') ?? front.querySelector('button')));
}

const choice = (label, onclick, autofocus = false) => element('button', { className: 'choice', textContent: label, onclick, autofocus });

/// From its tile to the whole screen, and back.
function zoom(backwards) {
  if (matchMedia('(prefers-reduced-motion: reduce)').matches) return Promise.resolve();
  const from = lastTile.getBoundingClientRect();
  const small = {
    transform: `translate(${from.x}px, ${from.y}px) scale(${from.width / innerWidth}, ${from.height / innerHeight})`,
    opacity: 0.3,
  };
  const steps = [
    { ...small, transformOrigin: '0 0' },
    { transform: 'none', transformOrigin: '0 0', opacity: 1 },
  ];
  return $('#game').animate(backwards ? steps.reverse() : steps, { duration: backwards ? 260 : 360, easing: 'cubic-bezier(.3, .8, .3, 1)' })
    .finished;
}

function launch(game) {
  play('play');
  host('play', game.id);
}

function open(game) {
  play('open');
  focusOn(tileOf(game));
  show(
    '#game',
    picture(game),
    element(
      'div',
      { className: 'choices' },
      choice('Back to Menu', closeGame),
      choice('Play', () => launch(game), true),
    ),
  );
  zoom(false);
}

// Only when the game was already played on both sides, before they shared one save.
function askForSave({ id, ...dates }) {
  const day = side => new Date(dates[side] * 1000).toLocaleDateString('en', { day: 'numeric', month: 'long', year: 'numeric' });
  const keep = side => () => {
    hide('#problem');
    host('play', id, side);
  };
  const newest = dates.dolphin > dates.mako ? 'dolphin' : 'mako';
  play('open');
  show(
    '#problem',
    element('h1', { textContent: 'You have two saves for this game. Which one do you want to play? The other one will be kept aside.' }),
    choice(`From Dolphin, ${day('dolphin')}`, keep('dolphin'), newest === 'dolphin'),
    choice(`From Mako, ${day('mako')}`, keep('mako'), newest === 'mako'),
  );
}

function askForDolphin() {
  show(
    '#problem',
    element('h1', { textContent: 'This game needs Dolphin, a free app. Install it, open it once, then come back here.' }),
    choice('Not Now', () => hide('#problem')),
    ...(mac ? [] : [choice('I Have It', () => host('find-dolphin'))]),
    choice('Get Dolphin', () => host('get-dolphin'), true),
  );
}

async function closeGame() {
  await zoom(true);
  hide('#game');
}

const appearances = ['Light', 'Dark', 'Automatic'];
function set(key, value) {
  state.settings[key] = value;
  play('select');
  host('set', key, value);
  applySettings();
}

function applySettings() {
  document.documentElement.dataset.appearance = state.settings.appearance ?? 'Light';
  if ($('#settings').hidden) return;
  const at = [...$('#settings').querySelectorAll('button')].indexOf(document.activeElement);
  drawSettings();
  focusOn($('#settings').querySelectorAll('button')[Math.max(at, 0)]);
}

function drawSettings() {
  const { version, folders, appearance = 'Light', fullscreen = 'On' } = state.settings;
  const setting = (label, value, onclick) =>
    element('button', { className: 'setting', onclick }, label, element('span', { textContent: value }));
  show(
    '#settings',
    element('h1', { textContent: 'Settings' }),
    setting('Add a games folder', folders, () => host('add-folder')),
    setting('Look for new games', state.games ? `${state.games.length} ${state.games.length === 1 ? 'game' : 'games'}` : 'Looking…', () =>
      reload('reload'),
    ),
    setting('Download the pictures again', '', () => reload('forget-pictures')),
    setting('Sound', soundChoice(), () => set('sound', soundChoices[(soundChoices.indexOf(soundChoice()) + 1) % 3])),
    setting('Appearance', appearance, () => set('appearance', appearances[(appearances.indexOf(appearance) + 1) % 3])),
    setting('Full screen', fullscreen, () => set('fullscreen', fullscreen === 'On' ? 'Off' : 'On')),
    setting('Back to Menu', '', () => hide('#settings')),
    element('p', { textContent: `Mako ${version}` }),
  );
}

function drawControllers() {
  const { controllers, joined } = state; // joined: how many players have pressed a button, or -1 out of the choice
  const choosing = joined >= 0;
  const card = i => {
    const pad = choosing && i >= joined ? null : controllers[i];
    const waited = choosing && i === joined;
    const icon = $('#controllers-button svg').cloneNode(true);
    const battery = pad?.battery >= 0 ? `Battery ${pad.battery} %` : '';
    return element(
      'div',
      { className: `player ${pad ? '' : 'absent'} ${waited ? 'waited' : ''}` },
      element('b', { textContent: `P${i + 1}` }),
      icon,
      element('span', { textContent: pad?.name ?? (waited ? 'Press any button' : 'No controller') }),
      element('span', { textContent: battery }),
    );
  };
  show(
    '#controllers',
    element('h1', { textContent: 'Controllers' }),
    element('div', { className: 'players' }, ...[0, 1, 2, 3].map(card)),
    element('p', {
      textContent: choosing
        ? `Player ${joined + 1}, press any button on your controller.${joined ? ' Everyone is here? Player 1, press again.' : ''}`
        : 'Press L or R to see which controller is which.',
    }),
    ...(choosing
      ? [choice('Done', () => host('order', 'stop'))]
      : [
          choice('Back to Menu', () => hide('#controllers')),
          ...(controllers.length > 1 ? [choice('Choose Players', () => host('order', 'start'))] : []),
        ]),
  );
}

function reload(how) {
  state.games = null;
  drawGrid();
  applySettings();
  host(how);
}

// ---- What the app says

function receive(news) {
  if (news.settings) {
    state.settings = news.settings;
    applySettings();
  }
  if (news.controllers) {
    if (news.joined !== state.joined && !$('#controllers').hidden) play('select');
    state.controllers = news.controllers;
    state.joined = news.joined ?? -1;
    $('#controllers-button b').textContent = state.controllers.length;
    if (!$('#controllers').hidden) drawControllers();
  }
  if (news.pressed !== undefined && !$('#controllers').hidden) {
    const card = $('.players').children[news.pressed];
    card?.classList.add('pressed');
    setTimeout(() => card?.classList.remove('pressed'), 300);
  }
  if (news.held !== undefined) state.held = news.held;
  if (news.saved) saving.get(news.saved)?.(news.result);
  if (news.games) {
    state.games = news.games
      .map(describe)
      .sort((a, b) => a.title.localeCompare(b.title, undefined, { numeric: true, sensitivity: 'base' }));
    drawGrid();
    applySettings();
    if (app) fetchPictures(state.games);
  }
  if (news.stage) {
    if (news.stage === 'paused') play('select');
    // The game's picture stays as it is while the window fades out.
    const wait = state.stage === 'loading' && news.stage === 'playing' ? 500 : 0;
    state.stage = news.stage;
    const change = () => {
      if (state.playing || !wait) document.body.dataset.stage = state.stage;
    };
    if (wait) setTimeout(change, wait);
    else change();
    focusOn($('#running [autofocus]'));
  }
  if (news.playing) {
    state.playing = state.games.find(game => game.id === news.playing);
    show(
      '#running',
      element('h1', { textContent: state.playing.title }),
      element('p', { textContent: 'Save in the game before you quit it.' }),
      choice('Continue', () => host('resume'), true),
      choice('Quit Game', () => host('stop')),
      element('p', { className: 'hint', textContent: 'To pause, hold both small middle buttons of the controller for a second.' }),
    );
  } else if (news.playing === null) {
    delete document.body.dataset.stage;
    state.stage = null;
    hide('#running');
    if (news.crashed) problem(`${state.playing.title} stopped unexpectedly.`);
    state.playing = null;
  }
  if (news.problem) problem(news.problem);
  if (news.needsDolphin) askForDolphin();
  if (news.twoSaves) askForSave(news.twoSaves);
}

window.receive = receive; // called by the app

const problem = text =>
  show(
    '#problem',
    element('h1', { textContent: text }),
    choice('OK', () => hide('#problem')),
  );

// ---- Controllers, keyboard and mouse, as actions

const steps = { left: -1, up: -1, right: 1, down: 1 };

function act(action) {
  if (state.stage === 'inside') {
    if (action === 'back') host('pause'); // Escape: the controller goes to the game
    return;
  }
  const before = document.activeElement;
  const page = state.page;
  perform(action);
  if (document.activeElement !== before && action in steps && state.page === page) play('move');
}

function perform(action) {
  const front = screen(),
    focused = document.activeElement;
  if (action === 'confirm') return focused.click();
  if (action === 'back') {
    if (front.id === 'game') closeGame();
    else if (front.id === 'menu') focusOn(lastTile);
    else if (state.joined >= 0) host('order', 'stop');
    else if (front.id === 'running') host('resume');
    else hide(`#${front.id}`);
    return;
  }
  const step = steps[action];
  if (front.id !== 'menu') {
    // a row or a column of buttons
    const buttons = [...front.querySelectorAll('button')];
    return focusOn(buttons[buttons.indexOf(focused) + step]);
  }
  if (!focused.matches('.tile')) {
    const bar = [...document.querySelectorAll('.round')];
    if (action === 'up') focusOn(lastTile);
    if (action === 'left' || action === 'right') focusOn(bar[bar.indexOf(focused) + step]);
    return;
  }
  const tiles = all(),
    slot = tiles.indexOf(focused) % perPage,
    column = slot % columns;
  const across = action === 'left' || action === 'right';
  const x = state.page * columns + column + (across ? step : 0),
    y = Math.floor(slot / columns) + (across ? 0 : step);
  const target = Math.floor(x / columns) * perPage + y * columns + (x % columns);
  if (action === 'down' && (y === rows || target >= tiles.length))
    return focusOn($(['#settings-button', '#controllers-button'][column] ?? '#quit-button'));
  if (x < 0 || y < 0) return;
  const otherPage = Math.floor(x / columns);
  if (target < tiles.length) focusOn(tiles[target]);
  else if (otherPage !== state.page && otherPage * perPage < tiles.length) focusOn(tiles.at(-1));
}

const keys = { ArrowLeft: 'left', ArrowRight: 'right', ArrowUp: 'up', ArrowDown: 'down', Enter: 'confirm', ' ': 'confirm', Escape: 'back' };
addEventListener('keydown', event => {
  if (event.metaKey || event.ctrlKey || !(event.key in keys)) return;
  event.preventDefault();
  if (!event.repeat || !['confirm', 'back'].includes(keys[event.key])) act(keys[event.key]);
});
addEventListener('mousemove', event => {
  // not mouseover: a page that slides under a still mouse is not a choice
  const target = event.target.closest('.tile, .round, .choice, .setting');
  if (target?.matches('button') && target !== document.activeElement) {
    play('move');
    focusOn(target);
  }
});
addEventListener('mousedown', event => event.preventDefault()); // the focus never goes to the background

// The app says what is held; a browser reads the controllers itself.
function heldOn(pad) {
  const down = i => (pad.buttons[i]?.pressed ? 1 : 0); // the standard layout: 0 is the bottom button, 9 is Start
  if (down(0) || down(9)) return 'confirm';
  if (down(1)) return 'back';
  const x = pad.axes[0] + down(15) - down(14),
    y = pad.axes[1] + down(13) - down(12);
  if (Math.max(Math.abs(x), Math.abs(y)) < 0.55) return null;
  return Math.abs(x) > Math.abs(y) ? (x > 0 ? 'right' : 'left') : y > 0 ? 'down' : 'up';
}

let held = 'confirm',
  nextRepeat = Infinity; // a button still down from a game, or from another window, does not count
function watchControllers(now) {
  requestAnimationFrame(watchControllers);
  if ((state.playing && state.stage !== 'paused') || !document.hasFocus()) {
    [held, nextRepeat] = ['confirm', Infinity];
    return;
  }
  const action = (app ? state.held : navigator.getGamepads().filter(Boolean).map(heldOn).find(Boolean)) || null;
  if (state.joined >= 0) {
    held = action; // these presses say who plays
  } else if (action !== held) {
    held = action;
    nextRepeat = now + 400;
    if (action) act(action);
  } else if (action && action !== 'confirm' && action !== 'back' && now >= nextRepeat) {
    nextRepeat = now + 120;
    act(action);
  }
}

// ---- A few made-up games, without the app

function demo(word, id) {
  const names = [
    'Azure Kingdom',
    'Block Party',
    'Cloud Racers',
    'Deep Harbor',
    'Ember Tactics',
    'Frost Golf',
    'Garden Quest',
    'Hollow Moon',
    'Island Mail',
    'Jungle Tennis',
    'Kite Heroes',
    'Lantern Town',
    'Metro Drift',
    'Night Library',
  ];
  if (word === 'ready') {
    receive({ settings: { version: 'demonstration', folders: 'Demonstration' }, controllers: [] });
    receive({
      games: names.map((title, i) => ({
        id: title.replace(' ', ''),
        title,
        header: '',
        file: title,
        wii: false,
        native: i % 3 === 0,
        banner: '',
        cover: null,
        logo: false,
      })),
    });
    const pads = () => navigator.getGamepads().filter(Boolean);
    const list = () => receive({ controllers: pads().map(pad => ({ name: pad.id.replace(/\s*\(.*/, ''), battery: -1 })) });
    for (const name of ['gamepadconnected', 'gamepaddisconnected']) addEventListener(name, list);
  }
  if (word === 'reload' || word === 'forget-pictures') demo('ready');
  if (word === 'play') receive({ playing: id, stage: 'paused' });
  if (word === 'stop') receive({ playing: null });
  if (word === 'add-folder') problem('Mako for Mac finds the games on your computer. This page only shows its menu.');
}

function tellTime() {
  const now = new Date();
  $('#clock time').textContent = now.toLocaleTimeString('en-GB', { hour: '2-digit', minute: '2-digit' });
  $('#clock span').textContent = now.toLocaleDateString('en-GB', { weekday: 'short', day: 'numeric', month: 'short' });
  setTimeout(tellTime, 60000 - (now % 60000));
}

$('#settings-button').onclick = () => {
  play('select');
  drawSettings();
};
$('#controllers-button').onclick = () => {
  play('select');
  drawControllers();
  host('controllers'); // the batteries have moved since
};
$('#quit-button').onclick = () => host('quit');
$('#previous').onclick = () => focusOn(all()[(state.page - 1) * perPage]);
$('#next').onclick = () => focusOn(all()[(state.page + 1) * perPage]);
for (const gesture of ['keydown', 'mousedown']) addEventListener(gesture, () => context.resume());
setInterval(tendMusic, 500);
tellTime();
drawGrid();
requestAnimationFrame(watchControllers);
host('ready');
