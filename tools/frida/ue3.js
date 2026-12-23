// UE3 object browser for R6Vegas2_Game.exe (Steam build). Load with tools/frida/fr.py.
// Read-only: nothing here writes to game memory.
//
// Layout found on the Steam build (offsets are exe RVAs / object field offsets):
//   GObjects  exe+0x1B1B618  TArray<UObject*> {Data, Num, Max}
//   GNames    exe+0x1B1D4A8  TArray of 12-byte records {char* Name, u32, u32 hash}
//   FName     one u32: low 19 bits = name index, high bits = instance number + 1 (0 = none)
//   UObject   +0x04 Index, +0x20 Outer, +0x24 Name, +0x28 Class
//   UProperty +0x34 Next, +0x38 ArrayDim, +0x3C ElementSize, +0x50 Offset
//   AActor    +0x160 Location (FVector)

const EXE = Process.enumerateModules()[0].base;
const GOBJ = EXE.add(0x1b1b618);
const GNAMES = EXE.add(0x1b1d4a8);

const OBJ_INDEX = 0x04, OBJ_OUTER = 0x20, OBJ_NAME = 0x24, OBJ_CLASS = 0x28;
const PROP_NEXT = 0x34, PROP_ARRAYDIM = 0x38, PROP_ELEMSIZE = 0x3c, PROP_OFFSET = 0x50;
const ACTOR_LOCATION = 0x160;
const NAME_INDEX_BITS = 19;

function nameEntry(i) {
  const n = GNAMES.add(4).readU32();
  if (i < 0 || i >= n) return '<bad ' + i + '>';
  const p = GNAMES.readPointer().add(i * 12).readPointer();
  return p.isNull() ? '<null>' : p.readCString();
}
function fname(v) {
  const idx = v & ((1 << NAME_INDEX_BITS) - 1), num = v >>> NAME_INDEX_BITS;
  return nameEntry(idx) + (num ? '_' + (num - 1) : '');
}
function objCount() { return GOBJ.add(4).readU32(); }
function objAt(i) { return GOBJ.readPointer().add(i * 4).readPointer(); }
function objName(o) { return fname(o.add(OBJ_NAME).readU32()); }
function objClass(o) { return o.add(OBJ_CLASS).readPointer(); }
function pathName(o) {
  let path = objName(o);
  for (let out = o.add(OBJ_OUTER).readPointer(); !out.isNull(); out = out.add(OBJ_OUTER).readPointer())
    path = objName(out) + '.' + path;
  return path;
}
function fullName(o) {
  if (o.isNull()) return 'None';
  const cls = objClass(o);
  return (cls.isNull() ? '?' : objName(cls)) + ' ' + pathName(o);
}
function findObjects(re, limit) {
  const r = [], n = objCount();
  for (let i = 0; i < n && r.length < limit; i++) {
    const o = objAt(i);
    if (!o.isNull() && re.test(fullName(o))) r.push({i, o, name: fullName(o)});
  }
  return r;
}

rpc.exports = {
  // Objects whose "Class Outer.Name" matches a regex (case-insensitive).
  find(re, limit) {
    return findObjects(new RegExp(re, 'i'), limit || 500).map(x => `${x.i} ${x.o} ${x.name}`).join('\n');
  },
  names(from, count) {
    const r = []; for (let i = from; i < from + count; i++) r.push(i + ' ' + nameEntry(i)); return r.join('\n');
  },
  objects(from, count) {
    const r = [];
    for (let i = from; i < from + count; i++) { const o = objAt(i); r.push(i + ' ' + (o.isNull() ? '-' : fullName(o))); }
    return r.join('\n');
  },
  // Property metadata (offset, size) for every property object matching a regex.
  props(re, limit) {
    return findObjects(new RegExp(re, 'i'), limit || 200)
      .filter(x => /Property /.test(x.name))
      .map(x => `${x.name}  offset=0x${x.o.add(PROP_OFFSET).readU32().toString(16)}` +
                ` size=${x.o.add(PROP_ELEMSIZE).readU32()} dim=${x.o.add(PROP_ARRAYDIM).readU32()}`)
      .join('\n');
  },
  // Actors in any loaded level within RADIUS Unreal units of (X, Y, Z), nearest first.
  near(x, y, z, radius) {
    const r = [], n = objCount();
    for (let i = 0; i < n; i++) {
      const o = objAt(i);
      if (o.isNull()) continue;
      const outer = o.add(OBJ_OUTER).readPointer();
      if (outer.isNull() || objName(objClass(outer)) !== 'Level') continue;
      const loc = o.add(ACTOR_LOCATION);
      const dx = loc.readFloat() - x, dy = loc.add(4).readFloat() - y, dz = loc.add(8).readFloat() - z;
      const d = Math.sqrt(dx * dx + dy * dy + dz * dz);
      if (d <= radius) r.push({d, line: `${d.toFixed(0).padStart(5)} ${i} ${o} ${fullName(o)}`});
    }
    return r.sort((a, b) => a.d - b.d).map(e => e.line).join('\n');
  },
  dump(addr, len) { return hexdump(ptr(addr), {length: len, header: false, ansi: false}); },
  readf32(addr) { return ptr(addr).readFloat(); },
  readu32(addr) { return ptr(addr).readU32(); },
};
