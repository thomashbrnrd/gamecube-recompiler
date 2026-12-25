const root = document.documentElement;
const saved = localStorage.getItem('theme');
if (saved) root.dataset.theme = saved;
document.getElementById('theme').onclick = () => {
  const dark = getComputedStyle(root).colorScheme === 'dark';
  localStorage.setItem('theme', root.dataset.theme = dark ? 'light' : 'dark');
};

function el(tag, props = {}, ...children) {
  const e = Object.assign(document.createElement(tag), props);
  e.append(...children);
  return e;
}
const num = (v, digits = 1) => v.toFixed(digits);

// The last scene is the heaviest; without a speed limit both reach the display's.
function heaviest(game) {
  return Object.entries(game.speed?.values ?? {}).filter(([scene]) => scene !== 'unlimited').at(-1);
}
