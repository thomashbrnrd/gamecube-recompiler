// Tries Mako on a fresh Windows, as a new player would: no Dolphin, then a real one, with a PS4 controller
// (virtual, by ViGEm; Windows Server has no driver for an Xbox one) and a tiny disc of ours that only shows a plain colour.
// node try.mjs <folder with Mako.exe> <folder with Dolphin> <folder for the pictures>
import { execFileSync, spawn } from 'node:child_process';
import { cpSync, existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [mako, dolphin, pictures] = process.argv.slice(2);
const { APPDATA, USERPROFILE } = process.env;
const wait = ms => new Promise(done => setTimeout(done, ms));
const powershell = code => execFileSync('powershell', ['-NoProfile', '-Command', code], { encoding: 'utf8' }).trim();
let failed = false;
function check(what, ok, details = '') {
  console.log(ok ? 'ok  ' : 'FAIL', what, details);
  failed ||= !ok;
}
async function until(what, seconds, test) {
  for (let i = 0; i < seconds * 4; i++) {
    const value = await test();
    if (value) {
      check(what, true, `(${i / 4} s)`);
      return value;
    }
    await wait(250);
  }
  check(what, false);
}
const running = name => powershell(`(Get-Process ${name} -ErrorAction SilentlyContinue | Select -First 1).Id`);
const front = () =>
  powershell(`Add-Type -Name W -Namespace N -MemberDefinition '[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow(); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr w, out uint p);'
    $p = 0; [void][N.W]::GetWindowThreadProcessId([N.W]::GetForegroundWindow(), [ref]$p); (Get-Process -Id $p).ProcessName`);
const picture = (
  name,
  bright = 0.5, // returns how many points are
) =>
  powershell(`Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $r = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds; $b = New-Object System.Drawing.Bitmap $r.Width, $r.Height
    [System.Drawing.Graphics]::FromImage($b).CopyFromScreen($r.Location, [System.Drawing.Point]::Empty, $r.Size); $b.Save('${join(pictures, name)}.png')
    $lit = 0; for ($x = 0; $x -lt $r.Width; $x += 8) { for ($y = 0; $y -lt $r.Height; $y += 8) { if ($b.GetPixel($x, $y).GetBrightness() -gt ${bright}) { $lit++ } } }; $lit`);

function makeDisc(file) {
  const disc = Buffer.alloc(4 << 20);
  disc.write('GMKE01', 0);
  disc.writeUInt32BE(0xc2339f3d, 0x1c);
  disc.write('Mako test disc', 0x20);
  disc.writeUInt32BE(0x81200000, 0x2450); // the loader: its start, then its size
  disc.writeUInt32BE(0x400, 0x2454);
  const code = {
    0: [0x3cc08120, 0x60c70040, 0x90e30000, 0x60c70044, 0x90e40000, 0x60c7004c, 0x90e50000, 0x4e800020], // gives its three functions
    64: [0x4e800020], // begin
    68: [0x38600000, 0x4e800020], // nothing to load
    76: [0x3c608120, 0x60630060, 0x4e800020], // where the program starts
    96: [
      ...[0x3c808010, 0x3884fffc, 0x3ca0eba0, 0x60a5eb80, 0x3cc00002, 0x60c65800, 0x7cc903a6], // the program: the colour,
      ...[0x94a40004, 0x4200fffc], // in 640x480 points of memory,
      0x3ce0cc00,
      ...Object.entries({
        8196: 0x476901ad,
        8200: 0x02ea5140,
        8204: 0x00030018,
        8208: 0x00020019,
        8212: 0x410c410c,
        8216: 0x40ed40ed,
        8220: 0x00100000,
        8228: 0x00100000,
        8264: 0x28500100,
        8192: 0x0f060001,
      }).flatMap(([register, value]) => [0x3d000000 + (value >>> 16), 0x61080000 + (value & 0xffff), 0x91070000 + Number(register)]), // on the TV,
      0x48000000, // and wait forever
    ],
  };
  for (const [at, words] of Object.entries(code))
    for (const [i, word] of words.entries()) disc.writeUInt32BE(word, 0x2460 + Number(at) + 4 * i);
  writeFileSync(file, disc);
}

mkdirSync(pictures, { recursive: true });
const games = join(USERPROFILE, 'Mes jeux d’été');
mkdirSync(games, { recursive: true });
makeDisc(join(games, 'Disque d’essai é.iso'));
mkdirSync(join(APPDATA, 'Mako'), { recursive: true });
writeFileSync(join(APPDATA, 'Mako', 'settings.txt'), `folder ${games}\n`);

// The page is driven through its debugging port. An administrator's app takes this setting only from here.
powershell(`$key = 'HKLM:\\Software\\Policies\\Microsoft\\Edge\\WebView2\\AdditionalBrowserArguments'
  [void](New-Item $key -Force); Set-ItemProperty $key 'Mako.exe' '--remote-debugging-port=9222 --remote-allow-origins=*'`);
const app = spawn(join(mako, 'Mako.exe'));
app.on('exit', code => console.log('Mako left with', code));
const target = await until('the page opens', 40, async () => {
  const list = await fetch('http://127.0.0.1:9222/json').then(
    r => r.json(),
    () => [],
  );
  return list.find(t => t.url.startsWith('https://mako.localhost'));
});
if (!target) {
  picture('0-no-page');
  console.log(powershell(`Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" | % CommandLine`).slice(0, 3000));
  process.exit(1);
}
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise(done => socket.addEventListener('open', done));
let last = 0;
const page = code =>
  new Promise(done => {
    const id = ++last;
    socket.addEventListener('message', function heard(event) {
      const answer = JSON.parse(event.data);
      if (answer.id !== id) return;
      socket.removeEventListener('message', heard);
      done(answer.result?.result?.value ?? answer.result?.exceptionDetails?.text);
    });
    socket.send(JSON.stringify({ id, method: 'Runtime.evaluate', params: { expression: code, returnByValue: true } }));
  });
const press = key => page(`dispatchEvent(new KeyboardEvent('keydown', { key: '${key}' }))`);

await until(
  'the disc is found, accents included',
  15,
  async () => (await page(`document.querySelector('.tile[data-id]')?.dataset.id`)) === 'GMKE01',
);
check('the page has the focus', await page('document.hasFocus()'));
picture('1-menu');
await page('window.kept = true');
powershell(`Add-Type -AssemblyName System.Windows.Forms; [System.Windows.Forms.SendKeys]::SendWait('{F5}')`);
await wait(1500);
check('F5 does not reload it', (await page('window.kept')) === true);
const second = spawn(join(mako, 'Mako.exe'));
await until('opened twice, the second one leaves', 10, () => second.exitCode !== null);
check('and the first one is in front', front() === 'Mako' && app.exitCode === null, front());
const pad = spawn('python', [join(import.meta.dirname, 'pad.py')], { stdio: ['pipe', 'inherit', 'inherit'] });
const hold = async (time, ...buttons) => {
  pad.stdin.write(buttons.map(b => `down ${b}\n`).join(''));
  await wait(time);
  pad.stdin.write(buttons.map(b => `up ${b}\n`).join(''));
  await wait(300);
};
await until('the controller is seen', 20, async () => (await page(`document.querySelector('#controllers-button b').textContent`)) === '1');
await wait(1000);
await hold(150, 'CROSS');
await wait(800);
picture('2-game');
check('its bottom button opens a game', await page(`!document.querySelector('#game').hidden`));
await hold(150, 'CROSS');
await until('without Dolphin, the player is told', 60, async () =>
  (await page(`document.querySelector('#problem').innerText`))?.includes('needs Dolphin'),
);
picture('3-needs-dolphin');
await hold(150, 'CIRCLE');

// Dolphin writes which controllers it finds
const theirs = join(APPDATA, 'Dolphin Emulator', 'Config');
mkdirSync(theirs, { recursive: true });
writeFileSync(join(theirs, 'Logger.ini'), '[Options]\nVerbosity = 4\nWriteToFile = True\n[Logs]\nCI = True\n');
cpSync(dolphin, join(USERPROFILE, 'Downloads', 'dolphin-x64'), { recursive: true });
await hold(150, 'CROSS');
await until('Dolphin starts', 60, () => running('Dolphin'));
const stage = () => page('document.body.dataset.stage');
check('behind its picture', (await stage()) === 'loading', await stage());
picture('4-curtain');
await until('then the picture leaves', 20, async () => (await stage()) === 'playing');
await wait(9000);
const colour = Number(picture('5-playing'));
check('the game is on the screen', colour > 6000, `${colour} bright points`);
check('Dolphin is in front', front() === 'Dolphin', front());
console.log(powershell(`(Get-CimInstance Win32_Process -Filter "Name='Dolphin.exe'").CommandLine`));
console.log(powershell(`Get-Process Dolphin | Select -Expand MainWindowTitle`));
const ours = join(APPDATA, 'Mako', 'Dolphin');
console.log('our Dolphin folder:', readdirSync(ours).join(' '));
console.log(powershell(`Get-ChildItem '${ours}' | ? LinkType | % { $_.Name + ' -> ' + $_.Target }`));

const device = readFileSync(join(ours, 'Config', 'GCPadNew.ini'), 'utf8').match(/^Device = (.*?)\r?$/m)?.[1];
const log = readFileSync(join(ours, 'Logs', 'dolphin.log'), 'utf8');
check('Dolphin knows the controller by the same name', !!device && log.includes(device), device);
console.log(
  log
    .split('\n')
    .filter(line => line.includes('evice'))
    .slice(0, 8)
    .join('\n'),
);

// The HOME menu
const work = () => Number(powershell(`(Get-Process Dolphin).TotalProcessorTime.TotalMilliseconds`));
const works = async () => {
  const before = work();
  await wait(1500);
  return work() - before;
};
await hold(1300, 'SHARE', 'OPTIONS');
await until('held, the two middle buttons bring the menu to the front', 5, () => front() === 'Mako');
await wait(1000);
const lit = Number(picture('6-home')),
  dim = Number(picture('6-home', 0.15));
check('and it can be seen', lit > 20 && lit < 3000, `${lit} bright points`);
check('with the game behind it', dim > 6000, `${dim} dim ones`);
let done = await works();
check('the game is frozen', done === 0, `${done} ms of work`);
await hold(150, 'CIRCLE');
await until('back to the game', 5, () => front() === 'Dolphin');
done = await works();
check('it goes on', done > 0, `${done} ms of work`);
picture('7-resumed');
await hold(1300, 'PS');
await until('so does the PS button', 5, () => front() === 'Mako');
await wait(1000);
await hold(150, 'DPAD_SOUTH');
check('Quit Game is chosen', (await page('document.activeElement.textContent')) === 'Quit Game');
await hold(150, 'CROSS');
const asked = Date.now();
check('behind its picture again', ['closing', undefined].includes(await stage()));
await until('Dolphin leaves when asked', 20, () => !running('Dolphin'));
check('by itself, before Mako loses patience', Date.now() - asked < 9500, `${Date.now() - asked} ms`);
await until('the menu is back in front', 5, () => front() === 'Mako');
check('no error is shown', await page(`document.querySelector('#problem').hidden && document.querySelector('#running').hidden`));
picture('8-back');
for (const root of [join(APPDATA, 'Dolphin Emulator'), join(USERPROFILE, 'Documents', 'Dolphin Emulator')])
  if (existsSync(root)) console.log(root, readdirSync(root, { recursive: true }).slice(0, 20).join(' | '));

await press('Escape');
await wait(600);
await page(`document.querySelector('#settings-button').click()`);
await wait(500);
await page(`document.querySelectorAll('.setting')[5].click()`);
await wait(1500);
picture('9-window');
check('full screen is off', readFileSync(join(APPDATA, 'Mako', 'settings.txt'), 'utf8').includes('fullscreen Off'));
await page(`window.chrome.webview.postMessage('add-folder')`);
await wait(4000);
picture('10-add-folder');
await page(`window.chrome.webview.postMessage('quit')`);
await until('Mako quits', 10, () => app.exitCode !== null);
check('without an error', app.exitCode === 0, app.exitCode);
pad.kill();
process.exit(failed ? 1 : 0);
