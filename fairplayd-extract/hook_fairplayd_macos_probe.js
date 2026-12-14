'use strict';
// Smoke-test Frida on macOS CoreFP fairplayd (x86_64 / arm64 — not fairplayd.O2).

const mod = Process.findModuleByName('fairplayd');
console.log('[macos-probe] arch=' + Process.arch + ' fairplayd=' + mod.base + ' size=' + mod.size);

const FAIRPLAY_IOS_MOD =
  'E3F56EA1EB249A7757F53B5320517D07D644FC0865EA59EB900BBBCB9539CA699B96AA3E1E40A40C5EFAC8C58188E9B13E7ED5BF2BC221F5D4121FDBE40B492A09AB44132506DB9991AE94F13820D12CFD5E2BD531774D83377FCBB19B7C804DD42558A4D2FAB4F99093197C5BA6CF7D688A18F3F156178C6ED8CC52E08CA2CAFD';

const captures = [];

function hex(buf) {
  return Array.from(new Uint8Array(buf))
    .map((b) => ('0' + b.toString(16)).slice(-2))
    .join('');
}

try {
  const bytes = FAIRPLAY_IOS_MOD.match(/.{2}/g).map((h) => parseInt(h, 16));
  const pat = bytes.map((b) => ('0' + b.toString(16)).slice(-2)).join(' ');
  const hits = Memory.scanSync(mod.base, mod.size, pat);
  console.log('[macos-probe] iOS leaf modulus hits in this binary: ' + hits.length);
} catch (e) {
  console.log('[macos-probe] scan skipped: ' + e);
}

const memcpy = Module.findExportByName(null, 'memcpy');
if (memcpy) {
  Interceptor.attach(memcpy, {
    onEnter(args) {
      const n = args[2].toInt32();
      if (n !== 128) return;
      const ret = this.returnAddress;
      if (ret.compare(mod.base) < 0 || ret.compare(mod.base.add(mod.size)) >= 0) return;
      console.log('[macos-probe] memcpy128 ret=' + ret);
      try {
        captures.push({ src: hex(args[1].readByteArray(128)), dst: hex(args[0].readByteArray(128)) });
      } catch (_) {}
    },
  });
}

rpc.exports = {
  listcaptures() {
    return captures;
  },
};