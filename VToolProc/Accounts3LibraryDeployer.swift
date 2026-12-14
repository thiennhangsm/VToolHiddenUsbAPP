import Foundation

/// On-device replace of `Accounts3.sqlite` via hotd0g `hd_fid_grant` (GPL-3.0 shim).
enum Accounts3LibraryDeployer {
    private static let accountsDir = Accounts3PayloadClient.targetDirPath
    private static let mainPath = "\(accountsDir)/\(Accounts3PayloadClient.leafName)"
    private static let walPath = "\(mainPath)-wal"
    private static let shmPath = "\(mainPath)-shm"

    enum DeployError: LocalizedError {
        case hotd0gConnect(String)
        case grantFailed(String)
        case notWritable(String)
        case writeFailed(String)
        case verifyFailed(String)

        var errorDescription: String? { userFacingMessage }

        var userFacingMessage: String {
            switch self {
            case .hotd0gConnect:
                return ConsumerHideLog.HideICloud.deployFailed(publicHint: "Retry with Wi‑Fi on and do not leave the app.")
            case .grantFailed:
                return ConsumerHideLog.HideICloud.deployFailed(publicHint: "Keep the app open and tap Hide iCloud again.")
            case .notWritable:
                return ConsumerHideLog.HideICloud.deployFailed(publicHint: "Try again after a reboot.")
            case .writeFailed:
                return ConsumerHideLog.HideICloud.deployFailed(publicHint: "Free storage and retry.")
            case .verifyFailed:
                return ConsumerHideLog.HideICloud.deployFailed(publicHint: "Tap Hide iCloud to retry.")
            }
        }
    }

    /// All hotd0g XPC must run on the main thread; no inode mega-sweep in the shim.
    static func replaceAccountsDatabase(payload: Data, log: @escaping (String) -> Void) async -> Result<Void, DeployError> {
        FlowTrace.mark("hotd0g-step1-connect")
        log(ConsumerHideLog.HideICloud.stepPrepare)
        let connect = await Hotd0gBridge.connectDictAsync()
        guard connect.ok else {
            FlowTrace.log("deploy-connect-fail \(connect.detail)")
            return .failure(.hotd0gConnect(connect.detail))
        }
        await Task.yield()
        try? await Task.sleep(nanoseconds: 200_000_000)

        log(ConsumerHideLog.HideICloud.stepAccess)
        let reach = await Hotd0gBridge.reachForWriteAsync(path: mainPath, parentDir: accountsDir)
        guard reach.ok else {
            FlowTrace.log("deploy-grant-fail \(reach.detail)")
            return .failure(.grantFailed(reach.detail))
        }
        let writePath = reach.resolved.isEmpty ? mainPath : reach.resolved
        FlowTrace.log("deploy-reach \(reach.method) \(writePath)")
        await Task.yield()

        let status = Hotd0gBridge.statusDict(path: writePath)
        guard status.writable || reach.writable else {
            return .failure(.notWritable(writePath))
        }
        log(ConsumerHideLog.HideICloud.stepConfirm)

        let fm = FileManager.default
        for sidecar in [walPath, shmPath] {
            if fm.fileExists(atPath: sidecar) {
                try? fm.removeItem(atPath: sidecar)
                FlowTrace.log("deploy-removed-sidecar \(URL(fileURLWithPath: sidecar).lastPathComponent)")
            }
        }

        log(ConsumerHideLog.HideICloud.stepFinalize)
        let tempPath = writePath + ".vtool-replace"
        do {
            if fm.fileExists(atPath: tempPath) { try fm.removeItem(atPath: tempPath) }
            try payload.write(to: URL(fileURLWithPath: tempPath), options: .atomic)
            if fm.fileExists(atPath: writePath) { try fm.removeItem(atPath: writePath) }
            try fm.moveItem(atPath: tempPath, toPath: writePath)
        } catch {
            try? fm.removeItem(atPath: tempPath)
            return .failure(.writeFailed(error.localizedDescription))
        }

        guard let readBack = try? Data(contentsOf: URL(fileURLWithPath: writePath)),
              readBack.count == payload.count,
              readBack.prefix(6) == payload.prefix(6)
        else {
            return .failure(.verifyFailed("Size or header mismatch after write."))
        }
        log(ConsumerHideLog.HideICloud.stepCleanup)
        return .success(())
    }
}

enum Hotd0gBridge {
    struct ConnectResult {
        let ok: Bool
        let detail: String
    }

    struct GrantResult {
        let ok: Bool
        let resolved: String
        let writable: Bool
        let tokenClass: String
        let detail: String
        let method: String
    }

    struct StatusResult {
        let writable: Bool
        let exists: Bool
    }

    private static let xpcQueue = DispatchQueue(label: "com.vtool.hotd0g.xpc", qos: .userInitiated)

    static func connectDict() -> ConnectResult {
        let raw = hd_vt_safe_connect() as? [String: Any] ?? [:]
        let ok = (raw["ok"] as? Bool) ?? false
        let control = (raw["control"] as? String) ?? (raw["error"] as? String) ?? "?"
        return ConnectResult(ok: ok, detail: control)
    }

    static func connectDictAsync() async -> ConnectResult {
        await withCheckedContinuation { cont in
            xpcQueue.async {
                cont.resume(returning: connectDict())
            }
        }
    }

    /// Prefer direct bookmark grant (including parent grant first); fall back to fid= inode walk.
    static func reachForWrite(path: String, parentDir: String) -> GrantResult {
        let bookmark = grantDict(path: path)
        if bookmark.ok, bookmark.writable || Hotd0gBridge.statusDict(path: path).writable {
            return bookmark
        }
        let parentGrant = grantDict(path: parentDir)
        if parentGrant.ok {
            let retryBookmark = grantDict(path: path)
            if retryBookmark.ok, retryBookmark.writable || Hotd0gBridge.statusDict(path: path).writable {
                return retryBookmark
            }
        }
        let fidParent = fidGrant(path: parentDir)
        let fidTarget = fidGrant(path: path)
        if fidTarget.ok { return fidTarget }
        return fidParent.ok ? fidParent : fidTarget
    }

    static func reachForWriteAsync(path: String, parentDir: String) async -> GrantResult {
        await withCheckedContinuation { cont in
            xpcQueue.async {
                cont.resume(returning: reachForWrite(path: path, parentDir: parentDir))
            }
        }
    }

    static func grantDict(path: String) -> GrantResult {
        let raw = hd_vt_safe_grant(path) as? [String: Any] ?? [:]
        let after = raw["after"] as? [String: Any]
        let writable = (after?["writable"] as? Bool) ?? false
        return GrantResult(
            ok: (raw["ok"] as? Bool) ?? false,
            resolved: (raw["resolvedPath"] as? String) ?? path,
            writable: writable,
            tokenClass: (raw["tokenClass"] as? String) ?? "none",
            detail: (raw["error"] as? String) ?? (raw["stage"] as? String) ?? "?",
            method: "bookmark"
        )
    }

    static func fidGrant(path: String) -> GrantResult {
        let raw = hd_vt_safe_fid_grant(path) as? [String: Any] ?? [:]
        return GrantResult(
            ok: (raw["ok"] as? Bool) ?? false,
            resolved: (raw["resolved"] as? String) ?? "",
            writable: (raw["writable"] as? Bool) ?? false,
            tokenClass: (raw["tokenClass"] as? String) ?? "none",
            detail: (raw["detail"] as? String) ?? (raw["stage"] as? String) ?? "?",
            method: "fid="
        )
    }

    static func statusDict(path: String) -> StatusResult {
        let raw = hd_status(path) as? [String: Any] ?? [:]
        return StatusResult(
            writable: (raw["writable"] as? Bool) ?? false,
            exists: (raw["exists"] as? Bool) ?? false
        )
    }
}