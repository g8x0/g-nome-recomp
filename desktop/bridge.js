// Desktop integration only. The upstream engine's game rules remain intact.
(() => {
  const config = window.GNOME_DESKTOP;
  for (const [k, v] of Object.entries(config.saved || {})) {
    if (k.startsWith('g-nome.') && localStorage.getItem(k) === null) localStorage.setItem(k, v);
  }
  const presets = {
    original: { scale: 1, msaa: 0, textures: 'nearest', sprites: 'sharp' },
    enhanced: { scale: 'auto', msaa: 4, textures: 'mipmap', sprites: 'sharp' },
  };
  if (config.preset && presets[config.preset]) localStorage.setItem('g-nome.graphics', JSON.stringify(presets[config.preset]));
  if (!localStorage.getItem('g-nome.graphics')) localStorage.setItem('g-nome.graphics', JSON.stringify(presets.enhanced));
  window.gnomeBackup = () => {
    const data = {};
    for (let i = 0; i < localStorage.length; i++) {
      const k = localStorage.key(i);
      if (k.startsWith('g-nome.')) data[k] = localStorage.getItem(k);
    }
    window.chrome?.webview?.postMessage(JSON.stringify({ kind: 'backup', data }));
  };
  let backupTimer;
  const set = Storage.prototype.setItem;
  Storage.prototype.setItem = function(k, v) {
    set.call(this, k, v);
    if (this === localStorage && String(k).startsWith('g-nome.')) {
      clearTimeout(backupTimer); backupTimer = setTimeout(window.gnomeBackup, 150);
    }
  };
  window.gnomePreset = (mode) => {
    for (const [key, value] of Object.entries(presets[mode])) {
      const select = document.getElementById('gfx-' + key);
      if (select) { select.value = String(value); select.dispatchEvent(new Event('change')); }
    }
    document.getElementById('screen')?.focus();
  };
  window.gnomeInspect = () => {
    const e = window.engine, r = e?.render3d?.renderer;
    return { title: document.title, loaded: !!e, mission: e?.mission?.status(),
      graphics: JSON.parse(localStorage.getItem('g-nome.graphics') || '{}'),
      renderer: r?.gl ? 'WebGL2' : 'software',
      gpu: r?.gl?.gl?.getParameter(r.gl.gl.RENDERER),
      renderScale: r?.scale,
      antialiasing: r?.gl?.ms?.samples,
      audio: {state: e?.audio?.ctx?.state, musicTrack: e?.music?.track, musicDecoded: !!e?.audio?.music?.buffer},
      log: document.getElementById('log')?.textContent?.slice(-12000),
      canvas: { width: document.getElementById('screen')?.width, height: document.getElementById('screen')?.height },
      storageKeys: Object.keys(localStorage), fileCount: config.files.length };
  };
  document.addEventListener('DOMContentLoaded', () => {
    const style = document.createElement('style');
    style.textContent = `html,body{height:100%;overflow:hidden;background:#000}main{padding:0;margin:0;max-width:none;height:100%;display:flex;flex-direction:column;align-items:center}main>h1,main>p,#picker,#log,#status,main>.row{display:none!important}#stage-wrap{flex:1;min-height:0;width:100%;display:flex;align-items:center;justify-content:center}#stage{width:min(100vw,calc((100vh - 2px)*4/3));max-width:none}#screen{width:100%;max-width:none;max-height:100vh;object-fit:contain}.desktop-settings main>.row{display:flex!important;flex-shrink:0;padding:8px;box-sizing:border-box;background:#15191c;width:100%;margin:0}.desktop-settings #stage{width:min(100vw,calc((100vh - 125px)*4/3))}.desktop-settings #status:not(:empty){display:block!important;color:#f2d28b}button,select{min-height:32px}:focus-visible{outline:2px solid #d9b96e;outline-offset:2px}`;
    document.head.append(style);
    document.title = 'G-Nome';
    if (config.testMission) {
      let skipped = false;
      const timer = setInterval(() => {
        const e = window.engine;
        if (!e) return;
        if (!skipped && e.plugins.some(p => p.ownsScreen)) {
          e.input.keyDown(0x1b); e.input.keyUp(0x1b); skipped = true;
        }
        if (e.clickRects.some(r => !r.off && r.script === 8344)) {
          clearInterval(timer);
          e.debug.startMission(Number(config.testMission), -1);
        }
      }, 100);
    }
  });
  window.addEventListener('error', (e) => console.error('Desktop game error:', e.error));
  document.addEventListener('keydown', (e) => {
    if (e.code === 'F11' || e.code === 'F10') {
      e.preventDefault(); e.stopImmediatePropagation();
      if (!e.repeat) window.chrome?.webview?.postMessage(JSON.stringify({kind: e.code === 'F11' ? 'fullscreen' : 'settings'}));
    }
  }, true);
})();
