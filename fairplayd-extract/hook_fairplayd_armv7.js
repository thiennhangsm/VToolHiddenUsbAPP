/**
 * fairplayd.O2 (armv7) — cert cluster trace + Bellcore signature capture
 *
 * Binary: fairplayd.O2 (UUID 5AEE5949-8911-3A3E-8F4A-C7DC4531C6C7 on mobileactivationd — use fairplayd's own UUID from image)
 * __TEXT vmaddr 0x4000, entry VA 0x6565a1 (LC_MAIN entryoff)
 *
 * Usage (32-bit iOS with fairplayd running):
 *   frida -U fairplayd -l hook_fairplayd_armv7.js
 *   # or attach by name:
 *   frida -U -n fairplayd -l hook_fairplayd_armv7.js
 *
 * After captures, recover PEM:
 *   python bellcore_recover_rsa.py --m 0x... --sig-correct 0x... --sig-faulty 0x...
 */

'use strict';

const LINKED_TEXT_VMADDR = 0x4000;

// Embedded leaf (from static RE)
const CERT_FILE_OFFSET = 0x80a478;
const CERT_VMA = 0x80e478; // __const: fileoff 0x80a478 → VA 0x80e478
const CERT_END_FILE = 0x80a6b0;
const POST_CERT_SPKI_FILE = 0x80a6b0; // secondary RSA pubkey, not leaf priv

const FAIRPLAYD_MODULUS_HEX =
  'E3F56EA1EB249A7757F53B5320517D07D644FC0865EA59EB900BBBCB9539CA699B96AA3E1E40A40C5EFAC8C58188E9B13E7ED5BF2BC221F5D4121FDBE40B492A09AB44132506DB9991AE94F13820D12CFD5E2BD531774D83377FCBB19B7C804DD42558A4D2FAB4F99093197C5BA6CF7D688A18F3F156178C6ED8CC52E08CA2CAFD';

// PC-relative `movt …, #0x80a*` cluster (cert / rodata table) — trace anchors
const CERT_CLUSTER_TRACE = [
  { name: 'wb_table_dispatch_a', va: 0x36390 },
  { name: 'wb_table_dispatch_b', va: 0x370da },
  { name: 'wb_table_dispatch_c', va: 0x83a02 },
  { name: 'wb_table_dispatch_d', va: 0xab512 },
  { name: 'wb_movw_80a5', va: 0x33048 }, // movw r2, #0x80a5 — table offset hint
];

// Optional: main entry for “daemon started” marker
const MAIN_ENTRY_VA = 0x6565a1;

const capturedSigs = [];

function moduleBase() {
  const m = Process.findModuleByName('fairplayd') || Process.findModuleByName('fairplayd.O2');
  if (!m) throw new Error('fairplayd module not found');
  return m.base;
}

function vaToPtr(va) {
  return moduleBase().add(va - LINKED_TEXT_VMADDR);
}

function hex(buf) {
  return Array.from(new Uint8Array(buf))
    .map((b) => ('0' + b.toString(16)).slice(-2))
    .join('');
}

function scanModulus() {
  const mod = Memory.alloc(128);
  const bytes = FAIRPLAYD_MODULUS_HEX.match(/.{2}/g).map((h) => parseInt(h, 16));
  Memory.writeByteArray(mod, bytes);
  const ranges = Process.enumerateRanges('r--').filter((r) => {
    const m = Process.findModuleByName('fairplayd');
    return m && r.base.compare(m.base) >= 0 && r.base.compare(m.base.add(m.size)) < 0;
  });
  for (const r of ranges) {
    try {
      const hits = Memory.scanSync(r.base, r.size, bytes.map((b) => ('0' + b.toString(16)).slice(-2)).join(' '));
      for (const h of hits) console.log('[scan] modulus N @ ' + h.address);
    } catch (e) {}
  }
}

function dumpCertBlob() {
  try {
    const p = vaToPtr(CERT_VMA);
    const len = CERT_END_FILE - CERT_FILE_OFFSET;
    const data = p.readByteArray(len);
    console.log('[cert] fairplayd.3333… DER @ ' + p + ' len=' + len);
    console.log(hexdump(data, { length: Math.min(len, 128), ansi: false }));
  } catch (e) {
    console.log('[cert] read failed (wrong image base?): ' + e);
  }
}

function watch128(label, ptr) {
  if (ptr.isNull()) return;
  try {
    const slice = ptr.readByteArray(128);
    const h = hex(slice);
    console.log('[' + label + '] 128-byte block @ ' + ptr);
    console.log(h.substring(0, 64) + '…');
    if (h.length === 256) capturedSigs.push({ label, when: Date.now(), sig: h });
  } catch (e) {}
}

function attachTrace(name, va) {
  const addr = vaToPtr(va);
  console.log('[trace] ' + name + ' @ ' + addr + ' (VA 0x' + va.toString(16) + ')');
  Interceptor.attach(addr, {
    onEnter(args) {
      this.tid = Process.getCurrentThreadId();
      console.log('[trace] ENTER ' + name + ' r0=' + args[0] + ' r1=' + args[1]);
    },
    onLeave(ret) {
      console.log('[trace] LEAVE ' + name + ' ret=' + ret);
    },
  });
}

// Heuristic: white-box sign often ends with 128-byte big-endian signature buffer.
// Hook memcpy destination when length is 128 (fairplayd imports memcpy @ stub).
function hookMemcpy128() {
  const memcpy = Module.findExportByName(null, 'memcpy');
  if (!memcpy) return;
  Interceptor.attach(memcpy, {
    onEnter(args) {
      const n = args[2].toInt32();
      if (n === 128) {
        const mod = Process.findModuleByName('fairplayd');
        if (mod) {
          const ret = this.returnAddress;
          if (ret.compare(mod.base) >= 0 && ret.compare(mod.base.add(mod.size)) < 0) {
            console.log('[memcpy128] dst=' + args[0] + ' src=' + args[1] + ' ret=' + ret);
            watch128('memcpy128-out', args[0]);
            watch128('memcpy128-in', args[1]);
          }
        }
      }
    },
  });
  console.log('[*] memcpy(.,.,128) filter inside fairplayd');
}

// Bellcore manual fault: log candidate (m, sig) pairs — you still need a faulty sig from GLitch/EM.
function printBellcoreRecipe() {
  console.log('\n[Bellcore] Recover leaf key after you have m, sig_ok, sig_faulty (128 bytes each):');
  console.log('  python bellcore_recover_rsa.py --m 0x<sha1_digest_info> --sig-correct 0x... --sig-faulty 0x...');
  console.log('  openssl rsa -in recovered.pem -noout -modulus  # expect ' + FAIRPLAYD_MODULUS_HEX.substring(0, 32) + '…\n');
}

function main() {
  console.log('fairplayd.O2 armv7 hook — cert cluster + Bellcore capture helpers');
  console.log('module base ' + moduleBase());
  dumpCertBlob();
  scanModulus();

  Interceptor.attach(vaToPtr(MAIN_ENTRY_VA), {
    onEnter() {
      console.log('[main] fairplayd entry');
    },
  });

  CERT_CLUSTER_TRACE.forEach((s) => attachTrace(s.name, s.va));
  hookMemcpy128();
  printBellcoreRecipe();

  rpc.exports = {
    listcaptures() {
      return capturedSigs;
    },
    scancert() {
      dumpCertBlob();
      scanModulus();
    },
  };
}

setImmediate(main);