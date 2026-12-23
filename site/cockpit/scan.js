// The cockpit scan in section 6 ("See it"): a 3D scan of a cockpit, made from a recording with the mod, that one
// looks around in from the pilot's seat, on the monitor by dragging, in a headset's browser through WebXR.
//
// The page holds only the place for it (#scan, hidden). The scan shows up once this folder holds:
//   scans.json            {"scans": [{"id", "label", "file", "bytes", "matrix", "pano", "poster", "credit"}]}
//                         file: the scan as .spz; bytes: its size (for the progress ring); matrix: 16 numbers,
//                         column by column, from the scan's frame to the seat (eye at 0, metres, y up, -z ahead);
//                         pano: the world outside as an equirectangular picture; poster: a still from the seat;
//                         credit: who made the cockpit, in {"de", "en"}
//   lib/three.module.min.js, lib/three.core.min.js,
//   lib/addons/webxr/VRButton.js, lib/addons/postprocessing/Pass.js    (three.js 0.180, build/ and examples/jsm/)
//   lib/spark.module.min.js                                            (@sparkjsdev/spark 2.4.0, dist/)
// Without scans.json the place stays hidden and nothing more is loaded. The libraries and the scan itself are
// loaded only when the visitor climbs in, so the page stays as light as before.

const HERE = new URL('./', import.meta.url);
const box = document.getElementById('scan');

const T = {
  enter: {de: 'Ins Cockpit steigen', en: 'Climb into the cockpit'},
  loads: {de: 'lädt', en: 'loads'},
  loading: {de: 'Cockpit wird geladen …', en: 'Loading the cockpit …'},
  building: {de: 'Cockpit wird aufgebaut …', en: 'Building the cockpit …'},
  failed: {de: 'Der Scan ließ sich nicht laden.', en: 'The scan could not be loaded.'},
};
// a text in both languages; the page's stylesheet shows the one that is chosen
const both = (t, extra = '') => `<span lang="de">${t.de}${extra}</span><span lang="en">${t.en}${extra}</span>`;
const mb = (n) => (n / 1048576).toFixed(0) + ' MB';

async function start() {
  if (!box) return;
  let list;
  try {
    const res = await fetch(new URL('scans.json', HERE));
    if (!res.ok) return;
    list = (await res.json()).scans;
  } catch (e) { return; }
  if (!Array.isArray(list) || !list.length) return;

  const view = box.querySelector('.scan-view');
  const canvas = box.querySelector('canvas');
  const poster = box.querySelector('.scan-poster');
  const enter = box.querySelector('.scan-enter');
  const load = box.querySelector('.scan-load');
  const ring = load.querySelector('.ring');
  const status = load.querySelector('.scan-status');
  const picks = box.querySelector('.scan-picks');
  const credit = box.querySelector('.scan-credit');
  let cur = list[0];
  let viewer = null;

  list.forEach((s) => {
    const b = document.createElement('button');
    b.type = 'button'; b.className = 'button'; b.textContent = s.label; b.dataset.id = s.id;
    b.addEventListener('click', () => choose(s));
    picks.append(b);
  });
  if (list.length < 2) picks.hidden = true;

  function choose(s) {
    cur = s;
    picks.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.id === s.id)));
    credit.innerHTML = s.credit ? both(s.credit) : '';
    if (viewer) viewer.show(s);
    else {
      poster.style.backgroundImage = `url("${new URL(s.poster, HERE).href}")`;
      enter.innerHTML = both(T.enter) + `<small>${both(T.loads, ' ' + mb(s.bytes))}</small>`;
    }
  }
  choose(cur);
  box.hidden = false;

  enter.addEventListener('click', async () => {
    enter.disabled = true;
    try {
      const {makeViewer} = await import('./viewer.js');
      viewer = await makeViewer({view, canvas, poster, load, ring, status, both, T, HERE});
      viewer.show(cur);
    } catch (e) {
      console.error(e);
      load.hidden = false; status.innerHTML = both(T.failed);
      enter.disabled = false;
    }
  });
}

start();
