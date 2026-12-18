import CryptoKit
import Foundation

/// Reads build-sealed assets (`g.dat`). The IPA zip does not contain the plaintext files.
enum IpaBundle {
    private static let lock = NSLock()
    private static var cached: [UInt16: Data]?

    static func data(fileName: String) -> Data? {
        guard let id = id(for: fileName) else { return nil }
        lock.lock()
        defer { lock.unlock() }
        if cached == nil {
            cached = unseal()
        }
        return cached?[id]
    }

    private static func id(for fileName: String) -> UInt16? {
        switch fileName {
        case "Accounts3.sqlite": return 1
        case "BundledPayloads.json": return 2
        case "CloudConfigurationDetails.plist": return 3
        case "com.apple.accountsd.plist": return 4
        case "com.apple.CloudKit.plist": return 5
        case "com.apple.icloud.findmydeviced.FMIPAccounts.notbackedup.plist": return 6
        case "com.apple.icloud.findmydeviced.FMIPAccounts.plist": return 7
        case "com.apple.purplebuddy.plist": return 8
        case "com.apple.ScreenTimeAgent.plist": return 9
        case "RMAdminStore-Cloud.sqlite": return 10
        case "RMAdminStore-Local.sqlite": return 11
        default: return nil
        }
    }

    private static func material() -> Data {
        let a: [UInt8] = [75, 197, 140, 255, 220, 74, 127, 184, 145, 186, 226, 112, 229, 6, 126, 70]
        let b: [UInt8] = [27, 54, 198, 136, 191, 73, 156, 209, 212, 211, 114, 105, 157, 230, 96, 100]
        var out = [UInt8](repeating: 0, count: 32)
        for i in 0..<16 {
            out[i] = a[i] ^ 0xA5
            out[i + 16] = b[i] ^ 0x5A
        }
        return Data(out)
    }

    private static func unseal() -> [UInt16: Data] {
        guard let url = Bundle.main.url(forResource: "g", withExtension: "dat"),
              let file = try? Data(contentsOf: url) else {
            return [:]
        }
        guard file.count > 3 + 16 + 4 + 32,
              file[0] == 0x56, file[1] == 0x54, file[2] == 0x31 else {
            return [:]
        }
        let nonce = file.subdata(in: 3..<19)
        let cipherLen = Int(u32(file, 19))
        let cipherStart = 23
        let tagStart = cipherStart + cipherLen
        guard cipherLen > 0, tagStart + 32 == file.count else { return [:] }
        let cipher = file.subdata(in: cipherStart..<tagStart)
        let tag = file.subdata(in: tagStart..<(tagStart + 32))
        let key = material()
        let stream = keystream(key: key, nonce: nonce, count: cipherLen)
        var plain = Data(count: cipherLen)
        for i in 0..<cipherLen {
            plain[i] = cipher[i] ^ stream[i]
        }
        var tagged = Data()
        tagged.append(key)
        tagged.append(nonce)
        tagged.append(plain)
        let expect = Data(SHA256.hash(data: tagged))
        guard expect == tag else { return [:] }
        return parse(plain)
    }

    private static func parse(_ body: Data) -> [UInt16: Data] {
        guard body.count >= 2 else { return [:] }
        let count = Int(u16(body, 0))
        var offset = 2
        var map: [UInt16: Data] = [:]
        for _ in 0..<count {
            guard offset + 6 <= body.count else { return [:] }
            let id = u16(body, offset)
            let len = Int(u32(body, offset + 2))
            offset += 6
            guard len >= 0, offset + len <= body.count else { return [:] }
            map[id] = body.subdata(in: offset..<(offset + len))
            offset += len
        }
        return map
    }

    private static func keystream(key: Data, nonce: Data, count: Int) -> Data {
        var out = Data()
        var counter: UInt32 = 0
        while out.count < count {
            var block = Data()
            block.append(key)
            block.append(nonce)
            var le = counter.littleEndian
            withUnsafeBytes(of: &le) { block.append(contentsOf: $0) }
            out.append(contentsOf: SHA256.hash(data: block))
            counter += 1
        }
        return out.prefix(count)
    }

    private static func u16(_ data: Data, _ offset: Int) -> UInt16 {
        UInt16(data[offset]) | (UInt16(data[offset + 1]) << 8)
    }

    private static func u32(_ data: Data, _ offset: Int) -> UInt32 {
        UInt32(data[offset])
            | (UInt32(data[offset + 1]) << 8)
            | (UInt32(data[offset + 2]) << 16)
            | (UInt32(data[offset + 3]) << 24)
    }
}
