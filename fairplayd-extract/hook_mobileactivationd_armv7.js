/**
 * mobileactivationd (armv7) — capture activation private SecKeyRef / signatures
 * Binary: MobileActivation 96.60.1, UUID 5AEE5949-8911-3A3E-8F4A-C7DC4531C6C7
 *
 * Usage (on jailbroken armv7 device or 32-bit simulator with mobileactivationd):
 *   frida -U -n mobileactivationd -l hook_mobileactivationd_armv7.js
 *
 * Offsets are file/IDA-style from __TEXT base 0x4000 for this exact build.
 * Rebase: moduleBase + (offset - 0x4000) if your loader uses default slide.
 */

'use strict';

const TEXT_BASE = 0x4000;

function va(off) {
  const base = Module.findBaseAddress('mobileactivationd');
  if (!base) throw new Error('mobileactivationd not loaded');
  return base.add(off - TEXT_BASE);
}

function attach(name, offset, callbacks) {
  const addr = va(offset);
  console.log('[*] ' + name + ' @ ' + addr);
  Interceptor.attach(addr, callbacks);
}

function dumpSecKey(label, ref) {
  if (ref.isNull()) {
    console.log(label + ': null');
    return;
  }
  console.log(label + ' SecKeyRef ' + ref);
  const SecKeyCopyAttributeDictionary = Module.findExportByName('Security', 'SecKeyCopyAttributeDictionary');
  const SecKeyCopyExternalRepresentation = Module.findExportByName('Security', 'SecKeyCopyExternalRepresentation');
  if (SecKeyCopyExternalRepresentation) {
    const copy = new NativeFunction(SecKeyCopyExternalRepresentation, 'pointer', ['pointer', 'pointer']);
    const err = Memory.alloc(Process.pointerSize);
    Memory.writePointer(err, ptr(0));
    const data = copy(ref, err);
    if (!data.isNull()) {
      const len = ObjC.Object(data).length();
      const bytes = ObjC.Object(data).bytes().readByteArray(len);
      console.log(label + ' external_repr len=' + len);
      console.log(hexdump(bytes, { offset: 0, length: Math.min(len, 256), ansi: false }));
    }
  }
  if (SecKeyCopyAttributeDictionary) {
    const copyAttr = new NativeFunction(SecKeyCopyAttributeDictionary, 'pointer', ['pointer', 'pointer']);
    const err = Memory.alloc(Process.pointerSize);
    Memory.writePointer(err, ptr(0));
    const dict = copyAttr(ref, err);
    if (!dict.isNull()) console.log(label + ' attrs ' + ObjC.Object(dict).toString());
  }
}

// sub_a410 → SecKeyGeneratePair @ 0xa4c4 (thumb +1 already in offset below)
attach('SecKeyGeneratePair', 0xa4c4, {
  onEnter(args) {
    this.pub = this.context.r2;
    this.priv = this.context.r3;
    console.log('[SecKeyGeneratePair] bits=' + this.context.r0);
  },
  onLeave(ret) {
  },
});

// After pair created — sp+4 priv, sp+8 pub in sub_a410; hook return of GeneratePair via checking stack in onLeave of 0xa4ee
attach('post_SecKeyGeneratePair', 0xa4ee, {
  onLeave(ret) {
    console.log('[post_SecKeyGeneratePair] ret=' + ret);
  },
});

// sub_94e0 returns private SecKeyRef in r8 → r0 @ 0x96b4
attach('load_identity_return_priv', 0x96b4, {
  onEnter(args) {
    this.priv = this.context.r8;
  },
  onLeave(ret) {
    dumpSecKey('load_identity priv', this.priv);
    dumpSecKey('load_identity ret', ret);
  },
});

// sub_b888 → load_identity
attach('sub_b888_load_identity', 0xbade, {
  onLeave(ret) {
    console.log('[sub_b888] load_identity returned ' + this.context.r0);
  },
});

// lockcrypto_sign → SecKeyRawSign @ 0xa63a
attach('SecKeyRawSign', 0xa63a, {
  onEnter(args) {
    this.key = this.context.r0;
    this.pad = this.context.r1;
    this.dataLen = this.context.r2;
    this.digestPtr = this.context.r3;
    console.log('[SecKeyRawSign] key=' + this.key + ' pad=0x' + this.pad.toString(16) + ' dataLen=' + this.dataLen);
    dumpSecKey('signing key', this.key);
  },
  onLeave(ret) {
    console.log('[SecKeyRawSign] sig err/status=' + ret);
  },
});

// SecItemAdd after keygen @ 0x1b838
attach('SecItemAdd', 0x1b838, {
  onEnter(args) {
    console.log('[SecItemAdd] dict=' + this.context.r0);
  },
});

console.log('mobileactivationd armv7 hooks installed (activation identity, not fairplayd.O2 leaf)');