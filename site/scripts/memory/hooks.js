// In-page counters for check-memory.mjs, installed before the page's own scripts. They count WebGL objects and their
// bytes, draw calls, frames, animation frames, timers and audio contexts, and find three.js's renderer through its
// devtools hook. They hold no strong reference to anything the page would otherwise free.
export function hooks() {
  if (window.__h) return;
  const h = {
    draws: 0,
    screenDraws: 0,
    frames: 0,
    rafCalls: 0,
    fires: {},
    intervals: new Set(),
    timeouts: new Set(),
    rafPending: new Set(),
    contexts: [],
    renderers: [],
    scenes: [],
    audio: [],
    lost: 0,
    restored: 0,
    bfcache: 0,
    gcFreed: 0,
  };
  Object.defineProperty(window, "__h", { value: h });

  // check-memory.mjs --canvas-depth off: every WebGL canvas without a depth buffer, to test whether the page's frames
  // depend on it.
  if (window.__hooksNoCanvasDepth) {
    const getContext = HTMLCanvasElement.prototype.getContext;
    HTMLCanvasElement.prototype.getContext = function (type, attrs) {
      if (type === "webgl" || type === "webgl2") attrs = { ...attrs, depth: false };
      return getContext.call(this, type, attrs);
    };
  }

  // Bytes per texel or renderbuffer pixel, by sized internal format; RGB formats are stored as RGBA.
  const SIZED = {
    0x8058: 4, 0x8c43: 4, 0x881a: 8, 0x8814: 16, 0x8051: 4, 0x8c41: 4, 0x881b: 8, 0x8815: 16, 0x8229: 1, 0x822b: 2,
    0x822d: 2, 0x822f: 4, 0x822e: 4, 0x8230: 8, 0x81a5: 2, 0x81a6: 4, 0x8cac: 4, 0x88f0: 4, 0x8cad: 8, 0x8d48: 1,
    0x8d62: 2, 0x8056: 2, 0x8057: 2, 0x8c3a: 4, 0x8059: 4, 0x8d7c: 4,
  };
  const CHANNELS = { 0x1908: 4, 0x1907: 4, 0x1909: 1, 0x190a: 2, 0x1906: 1, 0x1902: 1, 0x84f9: 1 };
  const TYPE = { 0x1401: 1, 0x1400: 1, 0x140b: 2, 0x8d61: 2, 0x1406: 4, 0x1403: 2, 0x1402: 2, 0x1405: 4, 0x1404: 4, 0x84fa: 4, 0x8363: 2, 0x8033: 2, 0x8034: 2 };
  const bpp = (fmt, type) => SIZED[fmt] ?? (CHANNELS[fmt] ?? 4) * (type === 0x84fa ? 4 : TYPE[type] ?? 1);
  const CUBE = 0x8513;
  const faceTarget = (t) => (t >= 0x8515 && t <= 0x851a ? CUBE : t);
  const mipChain = (w, h, levels, per) => {
    let sum = 0;
    for (let l = 0; l < levels; l++) sum += Math.max(1, w >> l) * Math.max(1, h >> l) * per;
    return sum;
  };
  const fullLevels = (w, h) => Math.floor(Math.log2(Math.max(w, h, 1))) + 1;

  const states = new WeakMap();
  const ids = new WeakMap();
  let nextId = 1;
  const idOf = (o) => {
    if (!o) return 0;
    let id = ids.get(o);
    if (!id) ids.set(o, (id = nextId++));
    return id;
  };
  const registry = new FinalizationRegistry(({ map, id }) => {
    if (map.delete(id)) h.gcFreed++;
  });
  const st = (gl) => {
    let s = states.get(gl);
    if (s) return s;
    s = {
      tex: new Map(),
      rb: new Map(),
      buf: new Map(),
      prog: new Map(),
      shader: new Map(),
      fb: new Map(),
      vao: new Map(),
      unit: 0,
      boundTex: new Map(),
      boundBuf: new Map(),
      boundRb: null,
      drawFb: null,
    };
    states.set(gl, s);
    h.contexts.push(new WeakRef(gl));
    const canvas = gl.canvas;
    if (canvas && canvas.addEventListener) {
      canvas.addEventListener("webglcontextlost", () => {
        h.lost++;
        for (const k of ["tex", "rb", "buf", "prog", "shader", "fb", "vao"]) s[k].clear();
        s.boundTex.clear();
        s.boundBuf.clear();
        s.boundRb = null;
        s.drawFb = null;
      });
      canvas.addEventListener("webglcontextrestored", () => h.restored++);
    }
    return s;
  };
  const track = (map, o, entry) => {
    const id = idOf(o);
    map.set(id, entry);
    registry.register(o, { map, id }, o);
  };
  const untrack = (map, o) => {
    if (!o) return;
    map.delete(idOf(o));
    registry.unregister(o);
  };
  const texEntry = (s, target) => {
    const o = s.boundTex.get(s.unit)?.get(faceTarget(target));
    return o ? s.tex.get(idOf(o)) : undefined;
  };
  const texBytes = (e) => {
    let sum = 0;
    for (const v of e.levels.values()) sum += v;
    return e.storage + sum + e.mipExtra;
  };

  const after = {
    createTexture(s, _a, r) {
      if (r) track(s.tex, r, { storage: 0, levels: new Map(), mipExtra: 0, w: 0, h: 0, per: 4, faces: 1, attached: false });
    },
    deleteTexture: (s, a) => untrack(s.tex, a[0]),
    activeTexture(s, a) {
      s.unit = a[0];
    },
    bindTexture(s, a) {
      let m = s.boundTex.get(s.unit);
      if (!m) s.boundTex.set(s.unit, (m = new Map()));
      m.set(a[0], a[1]);
    },
    texStorage2D(s, a) {
      const e = texEntry(s, a[0]);
      if (!e) return;
      e.faces = a[0] === CUBE ? 6 : 1;
      e.w = a[3];
      e.h = a[4];
      e.per = bpp(a[2], 0);
      e.storage = mipChain(a[3], a[4], a[1], e.per) * e.faces;
    },
    texStorage3D(s, a) {
      const e = texEntry(s, a[0]);
      if (!e) return;
      e.per = bpp(a[2], 0);
      e.storage = mipChain(a[3], a[4], a[1], e.per) * a[5];
    },
    texImage2D(s, a) {
      const e = texEntry(s, a[0]);
      if (!e) return;
      let w;
      let ht;
      let type;
      if (a.length >= 8) {
        w = a[3];
        ht = a[4];
        type = a[7];
      } else {
        const src = a[5];
        w = src?.videoWidth || src?.displayWidth || src?.width || 0;
        ht = src?.videoHeight || src?.displayHeight || src?.height || 0;
        type = a[4];
      }
      const per = bpp(a[2], type);
      e.levels.set(`${a[0]}:${a[1]}`, w * ht * per);
      if (a[1] === 0) {
        e.w = w;
        e.h = ht;
        e.per = per;
        e.faces = faceTarget(a[0]) === CUBE ? 6 : 1;
        e.mipExtra = 0;
      }
    },
    texImage3D(s, a) {
      const e = texEntry(s, a[0]);
      if (e) e.levels.set(`${a[0]}:${a[1]}`, a[3] * a[4] * a[5] * bpp(a[2], a[8]));
    },
    compressedTexImage2D(s, a) {
      const e = texEntry(s, a[0]);
      const data = a[6];
      if (e) e.levels.set(`${a[0]}:${a[1]}`, data?.byteLength ?? 0);
    },
    generateMipmap(s, a) {
      const e = texEntry(s, a[0]);
      if (!e || e.storage > 0) return;
      const base = e.w * e.h * e.per;
      e.mipExtra = (mipChain(e.w, e.h, fullLevels(e.w, e.h), e.per) - base) * e.faces;
    },
    framebufferTexture2D(s, a) {
      const e = a[3] && s.tex.get(idOf(a[3]));
      if (e) e.attached = true;
    },
    framebufferTextureLayer(s, a) {
      const e = a[2] && s.tex.get(idOf(a[2]));
      if (e) e.attached = true;
    },
    createRenderbuffer(s, _a, r) {
      if (r) track(s.rb, r, { bytes: 0 });
    },
    deleteRenderbuffer: (s, a) => untrack(s.rb, a[0]),
    bindRenderbuffer(s, a) {
      s.boundRb = a[1];
    },
    renderbufferStorage(s, a) {
      const e = s.boundRb && s.rb.get(idOf(s.boundRb));
      if (e) e.bytes = a[2] * a[3] * bpp(a[1], 0);
    },
    renderbufferStorageMultisample(s, a) {
      const e = s.boundRb && s.rb.get(idOf(s.boundRb));
      if (e) e.bytes = a[3] * a[4] * bpp(a[2], 0) * Math.max(1, a[1]);
    },
    createBuffer(s, _a, r) {
      if (r) track(s.buf, r, { bytes: 0 });
    },
    deleteBuffer: (s, a) => untrack(s.buf, a[0]),
    bindBuffer(s, a) {
      s.boundBuf.set(a[0], a[1]);
    },
    bufferData(s, a) {
      const o = s.boundBuf.get(a[0]);
      const e = o && s.buf.get(idOf(o));
      if (!e) return;
      const x = a[1];
      if (typeof x === "number") e.bytes = x;
      else if (a.length >= 5 && a[4]) e.bytes = a[4] * (x.BYTES_PER_ELEMENT ?? 1);
      else e.bytes = x?.byteLength ?? 0;
    },
    createProgram(s, _a, r) {
      if (r) track(s.prog, r, {});
    },
    deleteProgram: (s, a) => untrack(s.prog, a[0]),
    createShader(s, _a, r) {
      if (r) track(s.shader, r, {});
    },
    deleteShader: (s, a) => untrack(s.shader, a[0]),
    createFramebuffer(s, _a, r) {
      if (r) track(s.fb, r, {});
    },
    deleteFramebuffer: (s, a) => untrack(s.fb, a[0]),
    bindFramebuffer(s, a) {
      if (a[0] === 0x8d40 || a[0] === 0x8ca9) s.drawFb = a[1];
    },
    createVertexArray(s, _a, r) {
      if (r) track(s.vao, r, {});
    },
    deleteVertexArray: (s, a) => untrack(s.vao, a[0]),
  };
  const draw = (s) => {
    h.draws++;
    if (!s.drawFb) h.screenDraws++;
  };
  for (const name of ["drawArrays", "drawElements", "drawArraysInstanced", "drawElementsInstanced", "drawRangeElements"])
    after[name] = draw;

  for (const C of [window.WebGLRenderingContext, window.WebGL2RenderingContext]) {
    if (!C) continue;
    const proto = C.prototype;
    for (const [name, fn] of Object.entries(after)) {
      const orig = proto[name];
      if (typeof orig !== "function") continue;
      proto[name] = function (...a) {
        const r = orig.apply(this, a);
        try {
          fn(st(this), a, r);
        } catch {
          // counting must never break the page
        }
        return r;
      };
    }
  }

  // Timers and animation frames: how many run, and how many are waiting to.
  const bump = (k) => (h.fires[k] = (h.fires[k] ?? 0) + 1);
  const oSetI = window.setInterval;
  const oClrI = window.clearInterval;
  const oSetT = window.setTimeout;
  const oClrT = window.clearTimeout;
  window.setInterval = function (fn, d = 0, ...rest) {
    const key = `interval ${Math.round(d)} ms`;
    const id = oSetI.call(window, function () {
      bump(key);
      return typeof fn === "function" ? fn.apply(this, rest) : undefined;
    }, d);
    h.intervals.add(id);
    return id;
  };
  window.clearInterval = function (id) {
    h.intervals.delete(id);
    h.timeouts.delete(id);
    return oClrI.call(window, id);
  };
  window.setTimeout = function (fn, d = 0, ...rest) {
    const key = d >= 1000 ? "timeout >= 1 s" : d > 0 ? "timeout < 1 s" : "timeout 0";
    const id = oSetT.call(window, function () {
      h.timeouts.delete(id);
      bump(key);
      return typeof fn === "function" ? fn.apply(this, rest) : undefined;
    }, d);
    h.timeouts.add(id);
    return id;
  };
  window.clearTimeout = function (id) {
    h.timeouts.delete(id);
    h.intervals.delete(id);
    return oClrT.call(window, id);
  };
  const oRaf = window.requestAnimationFrame;
  const oCaf = window.cancelAnimationFrame;
  let lastFrame = -1;
  window.requestAnimationFrame = function (cb) {
    const id = oRaf.call(window, (ts) => {
      h.rafPending.delete(id);
      h.rafCalls++;
      const before = h.screenDraws;
      try {
        return cb(ts);
      } finally {
        if (h.screenDraws !== before && ts !== lastFrame) {
          h.frames++;
          lastFrame = ts;
        }
      }
    });
    h.rafPending.add(id);
    return id;
  };
  window.cancelAnimationFrame = function (id) {
    h.rafPending.delete(id);
    return oCaf.call(window, id);
  };

  if (window.AudioContext) {
    const Base = window.AudioContext;
    window.AudioContext = class AudioContext extends Base {
      constructor(...a) {
        super(...a);
        h.audio.push(new WeakRef(this));
      }
    };
  }

  // Sound sources with an onended handler: each is one of CDP's JSEventListeners for as long as the node lives, so that
  // count moves with the music. Counted here to take them out.
  const ended = [];
  if (window.AudioScheduledSourceNode) {
    const d = Object.getOwnPropertyDescriptor(AudioScheduledSourceNode.prototype, "onended");
    Object.defineProperty(AudioScheduledSourceNode.prototype, "onended", {
      ...d,
      set(f) {
        if (f && !d.get.call(this)) ended.push(new WeakRef(this));
        d.set.call(this, f);
      },
    });
  }

  const devtools = new EventTarget();
  devtools.addEventListener("observe", (e) => {
    const o = e.detail;
    if (o?.isWebGLRenderer) h.renderers.push(new WeakRef(o));
    else if (o?.isScene) h.scenes.push(new WeakRef(o));
  });
  window.__THREE_DEVTOOLS__ = devtools;
  window.addEventListener("pageshow", (e) => {
    if (e.persisted) h.bfcache++;
  });

  const alive = (refs) => refs.map((r) => r.deref()).filter(Boolean);
  h.gl = () => alive(h.contexts).find((c) => !c.isContextLost()) ?? alive(h.contexts)[0] ?? null;
  // Chrome's performance timeline keeps entries (layout shifts, slow events) that point at nodes, up to a limit per
  // type: nodes they hold are no leak of the page's. How many it holds now.
  h.timeline = () =>
    new Promise((resolve) => {
      const out = {};
      const types = ["layout-shift", "event", "long-animation-frame", "largest-contentful-paint"].filter((t) =>
        PerformanceObserver.supportedEntryTypes.includes(t),
      );
      for (const t of types) {
        out[t] = 0;
        const o = new PerformanceObserver((list) => {
          out[t] = list.getEntries().length;
          o.disconnect();
        });
        o.observe({ type: t, buffered: true });
      }
      setTimeout(() => resolve(out), 300);
    });
  h.snapshot = () => {
    const gl = {
      contexts: 0,
      lostNow: 0,
      textures: 0,
      textureBytes: 0,
      targetTextures: 0,
      targetTextureBytes: 0,
      renderbuffers: 0,
      renderbufferBytes: 0,
      buffers: 0,
      bufferBytes: 0,
      programs: 0,
      shaders: 0,
      framebuffers: 0,
      vaos: 0,
      drawingBufferBytes: 0,
    };
    for (const c of alive(h.contexts)) {
      if (c.isContextLost()) {
        gl.lostNow++;
        continue;
      }
      gl.contexts++;
      const s = states.get(c);
      for (const e of s.tex.values()) {
        const b = texBytes(e);
        if (e.attached) {
          gl.targetTextures++;
          gl.targetTextureBytes += b;
        } else {
          gl.textures++;
          gl.textureBytes += b;
        }
      }
      for (const e of s.rb.values()) {
        gl.renderbuffers++;
        gl.renderbufferBytes += e.bytes;
      }
      for (const e of s.buf.values()) {
        gl.buffers++;
        gl.bufferBytes += e.bytes;
      }
      gl.programs += s.prog.size;
      gl.shaders += s.shader.size;
      gl.framebuffers += s.fb.size;
      gl.vaos += s.vao.size;
      const at = c.getContextAttributes() ?? {};
      const px = c.drawingBufferWidth * c.drawingBufferHeight;
      gl.drawingBufferBytes += px * (4 + (at.depth || at.stencil ? 4 : 0)) * (at.antialias ? 4 : 1);
    }
    gl.targetBytes = gl.targetTextureBytes + gl.renderbufferBytes;
    gl.totalBytes = gl.textureBytes + gl.targetBytes + gl.bufferBytes + gl.drawingBufferBytes;
    const r = alive(h.renderers).at(-1);
    let three = null;
    if (r) {
      three = {
        geometries: r.info.memory.geometries,
        textures: r.info.memory.textures,
        programs: r.info.programs?.length ?? 0,
        pixelRatio: r.getPixelRatio(),
        drawingBuffer: [r.domElement.width, r.domElement.height],
      };
      const set = new Set();
      for (const scene of alive(h.scenes))
        scene.traverse((o) => {
          const mats = o.material ? (Array.isArray(o.material) ? o.material : [o.material]) : [];
          for (const m of mats) {
            for (const v of Object.values(m)) if (v?.isTexture) set.add(v);
            if (m.uniforms) for (const u of Object.values(m.uniforms)) if (u?.value?.isTexture) set.add(u.value);
          }
        });
      let bytes = 0;
      for (const t of set) {
        const img = t.image;
        const mips = t.generateMipmaps && t.minFilter !== 1006 && t.minFilter !== 1003;
        bytes += Math.round((img?.width ?? 0) * (img?.height ?? 0) * 4 * (mips ? 4 / 3 : 1));
      }
      three.sceneTextures = set.size;
      three.sceneTextureBytes = bytes;
    }
    return {
      // Which document this is: a scenario that navigates by accident shows here.
      href: location.href,
      timeOrigin: performance.timeOrigin,
      gl,
      three,
      draws: h.draws,
      screenDraws: h.screenDraws,
      frames: h.frames,
      rafCalls: h.rafCalls,
      rafPending: h.rafPending.size,
      intervals: h.intervals.size,
      timeouts: h.timeouts.size,
      fires: { ...h.fires },
      audio: alive(h.audio).map((a) => ({ state: a.state, time: a.currentTime })),
      audioListeners: (() => {
        let n = 0;
        for (let i = ended.length - 1; i >= 0; i--) {
          const x = ended[i].deref();
          if (!x) ended.splice(i, 1);
          else if (x.onended) n++;
        }
        return n;
      })(),
      lost: h.lost,
      restored: h.restored,
      bfcache: h.bfcache,
      gcFreed: h.gcFreed,
      hidden: document.hidden,
      elements: document.getElementsByTagName("*").length,
      // Every node in the document, text and comments too: CDP's Nodes minus this is nodes kept alive outside it.
      documentNodes: (() => {
        let n = 1;
        const w = document.createTreeWalker(document, NodeFilter.SHOW_ALL);
        while (w.nextNode()) n++;
        return n;
      })(),
    };
  };
}
