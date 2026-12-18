import Foundation

/// Loads bundled `Accounts3.sqlite` from the IPA (no network download on device).
enum Accounts3PayloadClient {
    static let targetDirPath = "/private/var/mobile/Library/Accounts"
    static let leafName = "Accounts3.sqlite"

    enum LoadError: LocalizedError {
        case missingFromBundle
        case readFailed(String)
        case invalidPayload(String)

        var errorDescription: String? {
            switch self {
            case .missingFromBundle:
                return "Bundled account database is missing. Rebuild the IPA."
            case .readFailed(let detail): return "Could not read bundled Accounts3.sqlite: \(detail)"
            case .invalidPayload(let r): return r
            }
        }
    }

    /// Read + validate off the main actor (mapped bundle reads have crashed on some iOS 26 builds).
    static func loadBundledPayloadAsync() async -> Result<Data, LoadError> {
        await Task.detached(priority: .userInitiated) {
            loadBundledPayloadSync()
        }.value
    }

    private static func loadBundledPayloadSync() -> Result<Data, LoadError> {
        guard let data = IpaBundle.data(fileName: "Accounts3.sqlite") else {
            FlowTrace.mark("bundle-missing")
            return .failure(.missingFromBundle)
        }
        FlowTrace.mark("bundle-read-done")
        switch validateSQLiteBytes(data) {
        case .success(let normalized):
            FlowTrace.mark("bundle-validate-ok")
            FlowTrace.log("bundle-load-ok bytes=\(normalized.count)")
            return .success(normalized)
        case .failure(let err):
            FlowTrace.mark("bundle-validate-fail")
            return .failure(err)
        }
    }

    static func validateSQLiteBytes(_ data: Data) -> Result<Data, LoadError> {
        if data.count >= 3, data[0] == 0xEF, data[1] == 0xBB, data[2] == 0xBF {
            let stripped = data.dropFirst(3)
            guard stripped.count >= 16 else {
                return .failure(.invalidPayload("Bundle file too small — not a SQLite DB."))
            }
            return validateSQLiteHeader(Data(stripped))
        }
        guard data.count >= 16 else {
            return .failure(.invalidPayload("Bundle file too small — not a SQLite DB."))
        }
        return validateSQLiteHeader(data)
    }

    private static func validateSQLiteHeader(_ bytes: Data) -> Result<Data, LoadError> {
        if bytes[0] == UInt8(ascii: "{") {
            let preview = String(data: bytes.prefix(256), encoding: .utf8) ?? "(binary)"
            return .failure(.invalidPayload("Bundle file is not SQLite: \(preview.prefix(120))"))
        }
        let header = "SQLite"
        if let magic = String(data: bytes.prefix(6), encoding: .ascii), magic != header {
            return .failure(.invalidPayload("Missing SQLite header (got \(magic.isEmpty ? "?" : magic))."))
        }
        return .success(bytes)
    }
}