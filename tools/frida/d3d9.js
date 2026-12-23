// Direct3D 9 frame inspector for the running game (DXVK or native d3d9). Load with fr.py.
// Read-only apart from briefly hooking device methods while a capture runs.
//
//   device                 find the game's IDirect3DDevice9 (a pointer in the exe's .data)
//   capture <frames>       hook draw calls for that many frames and return every draw with its
//                          shaders, primitive counts and blend state
//   shader <ptr> <file>    save a shader's bytecode (GetFunction) to a file

const D3D9 = Process.getModuleByName('d3d9.dll');
const EXE = Process.enumerateModules()[0];

// IDirect3DDevice9 vtable indices
const VT = {
  QueryInterface: 0, Release: 2, Present: 17, GetRenderState: 58,
  DrawPrimitive: 81, DrawIndexedPrimitive: 82, DrawPrimitiveUP: 83, DrawIndexedPrimitiveUP: 84,
  GetVertexShader: 93, GetPixelShader: 108, GetTexture: 64,
};
// D3DRENDERSTATETYPE
const RS = { ZENABLE: 7, ZWRITEENABLE: 14, SRCBLEND: 19, DESTBLEND: 20, CULLMODE: 22, ALPHABLENDENABLE: 27,
             BLENDOP: 171, SRCBLENDALPHA: 207, DESTBLENDALPHA: 208 };
const IID_DEVICE9 = [0xD0223B96, 0xBF7A, 0x43fd, [0x92, 0xBD, 0xA4, 0x3B, 0x0D, 0x82, 0xB9, 0xEB]];

function guid(g) {
  const m = Memory.alloc(16);
  m.writeU32(g[0]); m.add(4).writeU16(g[1]); m.add(6).writeU16(g[2]);
  m.add(8).writeByteArray(g[3]);
  return m;
}
// A COM method of obj, callable without the `this` argument.
function vfn(obj, index, ret, args) {
  const f = new NativeFunction(obj.readPointer().add(index * 4).readPointer(), ret, ['pointer'].concat(args), 'stdcall');
  return (...a) => f(obj, ...a);
}
function inD3D9(p) { return p.compare(D3D9.base) >= 0 && p.compare(D3D9.base.add(D3D9.size)) < 0; }

let device = null;
function findDevice() {
  if (device) return device;
  const iid = guid(IID_DEVICE9), out = Memory.alloc(4);
  for (const r of Process.enumerateRanges('rw-')) {
    if (r.base.compare(EXE.base) < 0 || r.base.compare(EXE.base.add(EXE.size)) >= 0) continue;
    const u = new Uint32Array(r.base.readByteArray(r.size));
    for (let i = 0; i < u.length; i++) {
      if (u[i] < 0x10000) continue;
      const p = ptr(u[i]);
      // The vtable can be on the heap (the system d3d9.dll copies it per device); its methods are in d3d9.dll.
      let vt; try { vt = p.readPointer(); if (!inD3D9(vt.readPointer())) continue; } catch (e) { continue; }
      out.writePointer(NULL);
      let hr;
      try { hr = vfn(p, VT.QueryInterface, 'int', ['pointer', 'pointer'])(iid, out); } catch (e) { continue; }
      if (hr === 0 && !out.readPointer().isNull()) {
        vfn(out.readPointer(), VT.Release, 'uint', [])();
        device = p;
        return {device: p.toString(), at: r.base.add(i * 4).toString(), vtable: vt.toString()};
      }
    }
  }
  return null;
}

function capture(frames) {
  if (!findDevice()) throw new Error('device not found');
  const dev = device, vt = dev.readPointer();
  const getRS = vfn(dev, VT.GetRenderState, 'int', ['uint', 'pointer']);
  const getVS = vfn(dev, VT.GetVertexShader, 'int', ['pointer']);
  const getPS = vfn(dev, VT.GetPixelShader, 'int', ['pointer']);
  const getTex = vfn(dev, VT.GetTexture, 'int', ['uint', 'pointer']);
  const tmp = Memory.alloc(4);
  function rs(s) { getRS(s, tmp); return tmp.readU32(); }
  function shader(get) {
    tmp.writePointer(NULL); get(tmp);
    const s = tmp.readPointer();
    if (!s.isNull()) vfn(s, VT.Release, 'uint', [])();  // Get* AddRefs
    return s.toString();
  }
  function tex0() {
    tmp.writePointer(NULL); getTex(0, tmp);
    const t = tmp.readPointer();
    if (!t.isNull()) vfn(t, VT.Release, 'uint', [])();
    return t.toString();
  }

  const draws = [];
  let frame = 0, done = false;
  function record(kind, a) {
    if (frame < 1 || done) return;  // start at a frame boundary
    const blend = rs(RS.ALPHABLENDENABLE);
    draws.push({frame, kind, a, vs: shader(getVS), ps: shader(getPS), tex0: tex0(),
                blend, src: blend ? rs(RS.SRCBLEND) : 0, dst: blend ? rs(RS.DESTBLEND) : 0,
                zwrite: rs(RS.ZWRITEENABLE), cull: rs(RS.CULLMODE)});
  }
  const hooks = [];
  const at = i => vt.add(i * 4).readPointer();
  hooks.push(Interceptor.attach(at(VT.DrawIndexedPrimitive), {
    // (this, type, baseVertex, minIndex, numVertices, startIndex, primCount)
    onEnter(args) { if (args[0].equals(dev)) record('DIP', [args[1].toInt32(), args[4].toInt32(), args[6].toInt32()]); }
  }));
  hooks.push(Interceptor.attach(at(VT.DrawPrimitive), {
    onEnter(args) { if (args[0].equals(dev)) record('DP', [args[1].toInt32(), args[3].toInt32()]); }
  }));
  hooks.push(Interceptor.attach(at(VT.DrawPrimitiveUP), {
    onEnter(args) { if (args[0].equals(dev)) record('DPUP', [args[1].toInt32(), args[2].toInt32()]); }
  }));
  hooks.push(Interceptor.attach(at(VT.DrawIndexedPrimitiveUP), {
    onEnter(args) { if (args[0].equals(dev)) record('DIPUP', [args[1].toInt32(), args[3].toInt32(), args[4].toInt32()]); }
  }));
  hooks.push(Interceptor.attach(at(VT.Present), {
    onEnter(args) { if (args[0].equals(dev)) { if (frame >= frames) done = true; frame++; } }
  }));
  const t0 = Date.now();
  while (!done && Date.now() - t0 < 60000) Thread.sleep(0.05);
  hooks.forEach(h => h.detach());
  Interceptor.flush();
  return {frames: frame - 1, draws};
}

// Saves the textures bound to stages 0..stages-1 for the next DrawIndexedPrimitive with the given
// vertex and primitive counts, as <prefix><stage>.bin (level 0, raw) plus a description. The copy
// is made on the render thread, inside the draw call.
function dumpTextures(numVertices, primCount, stages, prefix) {
  if (!findDevice()) throw new Error('device not found');
  const dev = device, vt = dev.readPointer();
  const getTex = vfn(dev, VT.GetTexture, 'int', ['uint', 'pointer']);
  const tmp = Memory.alloc(4), desc = Memory.alloc(32), lock = Memory.alloc(8);
  let result = null;
  const hook = Interceptor.attach(vt.add(VT.DrawIndexedPrimitive * 4).readPointer(), {
    onEnter(args) {
      if (result || !args[0].equals(dev) || args[4].toInt32() !== numVertices || args[6].toInt32() !== primCount) return;
      result = [];
      for (let s = 0; s < stages; s++) {
        tmp.writePointer(NULL); getTex(s, tmp);
        const t = tmp.readPointer();
        if (t.isNull()) { result.push({stage: s, texture: null}); continue; }
        // IDirect3DTexture9: GetLevelDesc 17, LockRect 19, UnlockRect 20, Release 2
        vfn(t, 17, 'int', ['uint', 'pointer'])(0, desc);
        const info = {stage: s, texture: t.toString(), format: desc.readU32(), pool: desc.add(12).readU32(),
                      width: desc.add(24).readU32(), height: desc.add(28).readU32()};
        const hr = vfn(t, 19, 'int', ['uint', 'pointer', 'pointer', 'uint'])(0, lock, NULL, 0x10 /* READONLY */);
        info.lock = hr;
        if (hr === 0) {
          const pitch = lock.readS32(), bits = lock.add(4).readPointer();
          const fmt = info.format;  // DXT block rows hold 4 pixel rows
          const rows = (fmt === 0x31545844 || fmt === 0x35545844 || fmt === 0x33545844) ? Math.ceil(info.height / 4) : info.height;
          info.pitch = pitch;
          const f = new File(prefix + s + '.bin', 'wb'); f.write(bits.readByteArray(pitch * rows)); f.close();
          vfn(t, 20, 'int', ['uint'])(0);
        }
        vfn(t, VT.Release, 'uint', [])();
        result.push(info);
      }
    }
  });
  const t0 = Date.now();
  while (!result && Date.now() - t0 < 60000) Thread.sleep(0.05);
  hook.detach();
  Interceptor.flush();
  return result;
}

rpc.exports = {
  device() { return findDevice(); },
  dumptextures(numVertices, primCount, stages, prefix) { return dumpTextures(numVertices, primCount, stages, prefix); },
  capture(frames) { return capture(frames || 1); },
  shader(p, file) {
    const s = ptr(p), size = Memory.alloc(4);
    const getFunction = vfn(s, 4, 'int', ['pointer', 'pointer']);  // IDirect3DPixelShader9::GetFunction
    size.writeU32(0);
    getFunction(NULL, size);
    const n = size.readU32(), buf = Memory.alloc(n);
    getFunction(buf, size);
    const f = new File(file, 'wb'); f.write(buf.readByteArray(n)); f.close();
    return n;
  },
};
