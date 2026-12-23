// The cockpit scan's viewer, loaded by scan.js only when the visitor climbs in. The seat stays where it is: one
// looks around by dragging (or in a headset by turning the head). The cockpit is a Gaussian splat (Spark), the
// world outside a panorama behind it. The import map in index.html points three and Spark into lib/.
import * as THREE from 'three';
import {VRButton} from 'three/addons/webxr/VRButton.js';
import {SparkRenderer, SplatMesh} from '@sparkjsdev/spark';

export async function makeViewer({view, canvas, poster, load, ring, status, both, T, HERE}) {
  const r = new THREE.WebGLRenderer({canvas, antialias: false});
  r.setPixelRatio(Math.min(devicePixelRatio, 1.5));
  r.xr.enabled = true;
  r.xr.setReferenceSpaceType('local');
  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x0a0d10);
  scene.add(new SparkRenderer({renderer: r}));
  const cam = new THREE.PerspectiveCamera(80, 16 / 9, 0.01, 3000);
  scene.add(cam);
  // the cockpit and its panorama hang in one group, so that in the headset the seat can be put where the head is
  const world = new THREE.Group();
  scene.add(world);

  let cur = null, token = 0;
  async function show(s) {
    const my = ++token;
    if (cur) { world.remove(cur); cur.dispose?.(); cur = null; }
    poster.hidden = true;
    load.hidden = false; ring.classList.remove('spin'); ring.style.setProperty('--p', 0);
    status.innerHTML = both(T.loading);
    try {
      const res = await fetch(new URL(s.file, HERE));
      if (!res.ok) throw new Error('HTTP ' + res.status);
      const total = s.bytes || Number(res.headers.get('content-length')) || 0;
      const rd = res.body.getReader(), parts = [];
      let got = 0;
      for (;;) {
        const {done, value} = await rd.read();
        if (done) break;
        if (my !== token) return;
        parts.push(value); got += value.length;
        const pc = total ? Math.min(99, Math.round(got / total * 100)) : 0;
        ring.style.setProperty('--p', pc);
        status.innerHTML = both(T.loading, ' ' + pc + ' %');
      }
      const bytes = new Uint8Array(await new Blob(parts).arrayBuffer());
      if (my !== token) return;
      ring.classList.add('spin'); status.innerHTML = both(T.building);
      const m = new SplatMesh({fileBytes: bytes, fileName: s.file, onLoad: () => { if (my === token) load.hidden = true; }});
      m.matrixAutoUpdate = false; m.matrix.fromArray(s.matrix);
      world.add(m); cur = m;
      if (s.pano) new THREE.TextureLoader().load(new URL(s.pano, HERE).href, (t) => {
        if (my !== token) return;
        t.mapping = THREE.EquirectangularReflectionMapping; t.colorSpace = THREE.SRGBColorSpace;
        scene.background = t;
      });
    } catch (e) {
      console.error(e);
      if (my === token) { ring.classList.remove('spin'); status.innerHTML = both(T.failed); }
    }
  }

  // --- looking around: drag with mouse, finger or pen; R or the button looks ahead again
  let yaw = 0, pitch = 0.18, drag = null;
  const reset = () => { yaw = 0; pitch = 0.18; };
  canvas.addEventListener('pointerdown', (e) => { drag = {x: e.clientX, y: e.clientY}; canvas.setPointerCapture(e.pointerId); view.classList.add('drag'); });
  canvas.addEventListener('pointermove', (e) => {
    if (!drag) return;
    const k = 0.0042;
    yaw += (e.clientX - drag.x) * k;
    pitch = Math.max(-1.45, Math.min(1.45, pitch + (e.clientY - drag.y) * k));
    drag = {x: e.clientX, y: e.clientY};
  });
  const up = () => { drag = null; view.classList.remove('drag'); };
  canvas.addEventListener('pointerup', up);
  canvas.addEventListener('pointercancel', up);
  view.addEventListener('keydown', (e) => { if (e.key.toLowerCase() === 'r') reset(); });

  const tools = view.querySelector('.scan-tools');
  tools.hidden = false;
  tools.querySelector('.scan-reset').addEventListener('click', reset);
  tools.querySelector('.scan-full').addEventListener('click', () => {
    if (document.fullscreenElement) document.exitFullscreen();
    else view.requestFullscreen?.();
  });
  // the headset button only where the browser can show VR (Quest Browser, for one)
  if (navigator.xr && await navigator.xr.isSessionSupported('immersive-vr').catch(() => false)) {
    const vb = VRButton.createButton(r);
    vb.removeAttribute('style'); vb.className = 'button';
    tools.append(vb);
  }

  function size() {
    const w = view.clientWidth, h = view.clientHeight;
    r.setSize(w, h, false); cam.aspect = w / h; cam.updateProjectionMatrix();
  }
  new ResizeObserver(size).observe(view);
  size();

  // in the headset the seat is put where the head is, at the start and with each press of the trigger
  let recenter = false;
  r.xr.addEventListener('sessionstart', () => {
    recenter = true;
    r.xr.getSession().addEventListener('select', () => { recenter = true; });
  });
  r.xr.addEventListener('sessionend', () => {
    world.position.set(0, 0, 0); world.rotation.set(0, 0, 0); scene.backgroundRotation.set(0, 0, 0);
  });

  // drawn only while the scan is on screen or in the headset
  let visible = true;
  new IntersectionObserver((en) => { visible = en[0].isIntersecting; }).observe(view);
  r.setAnimationLoop(() => {
    if (!visible && !r.xr.isPresenting) return;
    if (recenter && r.xr.isPresenting) {
      const xc = r.xr.getCamera(); xc.updateMatrixWorld(true);
      const p = new THREE.Vector3().setFromMatrixPosition(xc.matrixWorld);
      if (p.lengthSq() > 0) {
        const e = new THREE.Euler().setFromRotationMatrix(xc.matrixWorld, 'YXZ');
        world.position.copy(p); world.rotation.set(0, e.y, 0); scene.backgroundRotation.set(0, e.y, 0);
        recenter = false;
      }
    }
    if (!r.xr.isPresenting) cam.rotation.set(-pitch, -yaw, 0, 'YXZ');
    r.render(scene, cam);
  });

  return {show};
}
