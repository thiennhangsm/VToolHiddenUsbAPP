import Foundation

enum TweakOption: String, CaseIterable, Identifiable {
    case disableOTA
    case blockErase
    case screenTime
    case deleteAgent
    case skipMDM
    case hideICloud

    var id: String { rawValue }

    var maskBit: UInt32 {
        switch self {
        case .hideICloud: return 1 << 0
        case .skipMDM: return 1 << 1
        case .deleteAgent: return 1 << 2
        case .screenTime: return 1 << 3
        case .blockErase: return 1 << 4
        case .disableOTA: return 1 << 5
        }
    }

    var title: String {
        switch self {
        case .disableOTA: return "Disable OTA"
        case .blockErase: return "Block Erase"
        case .screenTime: return "Screen Time"
        case .deleteAgent: return "Delete Agent"
        case .skipMDM: return "Skip MDM"
        case .hideICloud: return "Hide iCloud"
        }
    }

    var iconName: String {
        switch self {
        case .disableOTA: return "arrow.down.circle.dotted"
        case .blockErase: return "shield.checkered"
        case .screenTime: return "hourglass"
        case .deleteAgent: return "cpu"
        case .skipMDM: return "key.horizontal"
        case .hideICloud: return "icloud.slash"
        }
    }
}

enum PayloadMenuDeployer {
    private static let tweaksPayloadURL = "https://thaigsmpro.com/ThaiGSMHidden/tweaks_payload.php"

    private struct ServerPayloadResponse: Decodable {
        let ok: Bool
        let error: String?
        let files: [ServerTweakFile]?
    }

    private struct ServerTweakFile: Decodable {
        let method: String?
        let domain: String?
        let rel_path: String?
        let target_dir: String?
        let leaf_name: String?
        let unlink_only: Bool?
        let data_b64: String?
    }

    struct ResolvedTarget {
        let label: String
        let targetPath: String
        let data: Data
        let unlinkOnly: Bool
        let isSQLite: Bool
        let isOptional: Bool

        var parentDir: String { (targetPath as NSString).deletingLastPathComponent }
    }

    @MainActor
    static func execute(
        selected: Set<TweakOption>,
        udid: String,
        serial: String,
        log: @escaping (String) -> Void,
        progress: ((Double, String) -> Void)? = nil
    ) async -> Bool {
        let mask = selected.reduce(UInt32(0)) { $0 | $1.maskBit }
        guard mask != 0 else {
            log("No function selected.")
            return false
        }

        progress?(0.08, "Preparing tasks…")
        let serverTargets = await fetchServerTargets(mask: mask, udid: udid, serial: serial, log: log)
        guard !serverTargets.isEmpty else {
            log("Unable to load task configuration.")
            return false
        }
        log("Configuration ready (\(serverTargets.count) items).")

        progress?(0.20, "Initializing…")
        var connect = Hotd0gBridge.connectDict()
        if !connect.ok {
            try? await Task.sleep(nanoseconds: 350_000_000)
            connect = Hotd0gBridge.connectDict()
        }
        guard connect.ok else {
            log("Hotd0g init failed: \(connect.detail)")
            return false
        }
        await Task.yield()
        try? await Task.sleep(nanoseconds: 200_000_000)

        return await deployTargets(serverTargets, log: log, progress: progress)
    }

    /// Reads a payload file pushed over USB into `Documents/` or `Documents/Payloads/`.
    static func localUsbPayloadData(forFileName fileName: String) -> Data? {
        guard let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first else {
            return nil
        }
        var candidates: [URL] = [
            docs.appendingPathComponent(fileName),
            docs.appendingPathComponent("Payloads", isDirectory: true).appendingPathComponent(fileName),
        ]
        for sub in ["account", "force", "combined", "screentime", "mdm", "forcefmi"] {
            candidates.append(
                docs.appendingPathComponent("Payloads", isDirectory: true)
                    .appendingPathComponent(sub, isDirectory: true)
                    .appendingPathComponent(fileName)
            )
        }
        for url in candidates {
            if FileManager.default.fileExists(atPath: url.path),
               let data = try? Data(contentsOf: url),
               !data.isEmpty {
                return data
            }
        }
        return nil
    }

    @MainActor
    static func deployTargets(
        _ targets: [ResolvedTarget],
        log: @escaping (String) -> Void,
        progress: ((Double, String) -> Void)? = nil
    ) async -> Bool {
        let fm = FileManager.default
        var appliedCount = 0
        var requiredFailure = false
        let total = max(targets.count, 1)

        for (index, item) in targets.enumerated() {
            let effectiveData: Data
            if !item.unlinkOnly, let usbData = localUsbPayloadData(forFileName: item.label) {
                effectiveData = usbData
                log("Using USB file for \(item.label) (\(usbData.count) bytes).")
            } else {
                effectiveData = item.data
            }
            let frac = 0.25 + 0.72 * (Double(index) / Double(total))
            progress?(frac, "Processing step \(index + 1) of \(total)…")

            var reach = Hotd0gBridge.reachForWrite(path: item.targetPath, parentDir: item.parentDir)
            if !reach.ok {
                try? await Task.sleep(nanoseconds: 400_000_000)
                reach = Hotd0gBridge.reachForWrite(path: item.targetPath, parentDir: item.parentDir)
            }
            var writePath = reach.resolved.isEmpty ? item.targetPath : reach.resolved
            var isWritable = reach.ok && (reach.writable || Hotd0gBridge.statusDict(path: writePath).writable)

            if !isWritable {
                let grandParent = (item.parentDir as NSString).deletingLastPathComponent
                let dirReach = Hotd0gBridge.reachForWrite(path: item.parentDir, parentDir: grandParent)
                let resolvedDir = dirReach.resolved.isEmpty ? item.parentDir : dirReach.resolved
                let dirStatus = Hotd0gBridge.statusDict(path: resolvedDir)
                if dirReach.ok && (dirReach.writable || dirStatus.writable) {
                    writePath = (resolvedDir as NSString).appendingPathComponent((item.targetPath as NSString).lastPathComponent)
                    isWritable = true
                } else {
                    let greatGrandParent = (grandParent as NSString).deletingLastPathComponent
                    let gpReach = Hotd0gBridge.reachForWrite(path: grandParent, parentDir: greatGrandParent)
                    let resolvedGP = gpReach.resolved.isEmpty ? grandParent : gpReach.resolved
                    let gpStatus = Hotd0gBridge.statusDict(path: resolvedGP)
                    if gpReach.ok && (gpReach.writable || gpStatus.writable) {
                        let targetDir = (resolvedGP as NSString).appendingPathComponent((item.parentDir as NSString).lastPathComponent)
                        try? fm.createDirectory(atPath: targetDir, withIntermediateDirectories: true)
                        writePath = (targetDir as NSString).appendingPathComponent((item.targetPath as NSString).lastPathComponent)
                        isWritable = true
                    }
                }
            }

            guard isWritable else {
                if item.isOptional {
                    log("Skipped optional \(item.label) (\(reach.detail)).")
                } else {
                    log("Required \(item.label) not writable (\(reach.detail)).")
                    requiredFailure = true
                }
                continue
            }

            await Task.yield()

            if item.unlinkOnly {
                if item.isSQLite {
                    cleanSQLiteSidecars(for: writePath, originalPath: item.targetPath, parentDir: item.parentDir, fm: fm)
                }
                if fm.fileExists(atPath: writePath) {
                    do {
                        try fm.removeItem(atPath: writePath)
                        if item.isSQLite {
                            cleanSQLiteSidecars(for: writePath, originalPath: item.targetPath, parentDir: item.parentDir, fm: fm)
                        }
                        log("Cleaned item #\(index + 1).")
                        appliedCount += 1
                    } catch {
                        if item.isSQLite,
                           let cleanDB = targets.first(where: { $0.isSQLite && !$0.unlinkOnly && !$0.data.isEmpty })?.data {
                            do {
                                try cleanDB.write(to: URL(fileURLWithPath: writePath), options: [])
                                cleanSQLiteSidecars(for: writePath, originalPath: item.targetPath, parentDir: item.parentDir, fm: fm)
                                log("Applied item #\(index + 1).")
                                appliedCount += 1
                                continue
                            } catch {}
                        }
                        if !item.isOptional { requiredFailure = true }
                        log("Failed to clean item #\(index + 1).")
                    }
                } else {
                    log("Item #\(index + 1) already clean.")
                }
                continue
            }

            if item.isSQLite {
                cleanSQLiteSidecars(for: writePath, originalPath: item.targetPath, parentDir: item.parentDir, fm: fm)
            }

            let tempPath = writePath + ".vtool-replace"
            do {
                if fm.fileExists(atPath: writePath) {
                    do {
                        try effectiveData.write(to: URL(fileURLWithPath: writePath), options: [])
                    } catch {
                        if fm.fileExists(atPath: tempPath) { try fm.removeItem(atPath: tempPath) }
                        try effectiveData.write(to: URL(fileURLWithPath: tempPath), options: .atomic)
                        try fm.removeItem(atPath: writePath)
                        try fm.moveItem(atPath: tempPath, toPath: writePath)
                    }
                } else {
                    do {
                        if fm.fileExists(atPath: tempPath) { try fm.removeItem(atPath: tempPath) }
                        try effectiveData.write(to: URL(fileURLWithPath: tempPath), options: .atomic)
                        try fm.moveItem(atPath: tempPath, toPath: writePath)
                    } catch {
                        try? fm.removeItem(atPath: tempPath)
                        try effectiveData.write(to: URL(fileURLWithPath: writePath), options: [])
                    }
                }

                if item.isSQLite {
                    cleanSQLiteSidecars(for: writePath, originalPath: item.targetPath, parentDir: item.parentDir, fm: fm)
                }

                if let readBack = try? Data(contentsOf: URL(fileURLWithPath: writePath)),
                   readBack.count == effectiveData.count {
                    log("Applied item #\(index + 1).")
                    appliedCount += 1
                } else if item.isOptional {
                    log("Skipped optional item #\(index + 1).")
                } else {
                    log("Verification failed for item #\(index + 1).")
                    requiredFailure = true
                }
            } catch {
                try? fm.removeItem(atPath: tempPath)
                if item.isOptional {
                    log("Skipped optional item #\(index + 1).")
                } else {
                    log("Failed to apply item #\(index + 1).")
                    requiredFailure = true
                }
            }
        }

        if !requiredFailure && appliedCount > 0 {
            progress?(1.0, "All selected tasks completed")
            return true
        }
        return false
    }

    /// Removes or truncates SQLite `-wal`, `-shm`, and `-journal` sidecars after granting access to each sidecar path.
    @MainActor
    private static func cleanSQLiteSidecars(
        for writePath: String,
        originalPath: String,
        parentDir: String,
        fm: FileManager
    ) {
        let basePaths = writePath == originalPath ? [writePath] : [writePath, originalPath]
        for base in basePaths {
            for suffix in ["-wal", "-shm", "-journal"] {
                let candidate = base + suffix
                let reach = Hotd0gBridge.reachForWrite(path: candidate, parentDir: parentDir)
                let resolved = reach.resolved.isEmpty ? candidate : reach.resolved
                if fm.fileExists(atPath: resolved) {
                    try? fm.removeItem(atPath: resolved)
                    if fm.fileExists(atPath: resolved) {
                        try? Data().write(to: URL(fileURLWithPath: resolved), options: [])
                    }
                }
            }
        }
    }

    private static func fetchServerTargets(
        mask: UInt32,
        udid: String,
        serial: String,
        log: @escaping (String) -> Void
    ) async -> [ResolvedTarget] {
        var components = URLComponents(string: tweaksPayloadURL)!
        components.queryItems = [
            URLQueryItem(name: "action", value: "fetch"),
            URLQueryItem(name: "mask", value: String(mask)),
            URLQueryItem(name: "udid", value: udid),
            URLQueryItem(name: "sn", value: serial),
            URLQueryItem(name: "sup", value: "1"),
            URLQueryItem(name: "fmi", value: "1"),
            URLQueryItem(name: "test_bypass", value: "0"),
        ]
        guard let url = components.url else { return [] }

        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 25)
        request.httpMethod = "GET"
        request.setValue("application/json", forHTTPHeaderField: "Accept")

        do {
            let (data, response) = try await URLSession.shared.data(for: request)
            let code = (response as? HTTPURLResponse)?.statusCode ?? -1
            guard (200..<300).contains(code) else {
                log("Unable to connect to server (HTTP \(code)).")
                return []
            }
            let decoded = try JSONDecoder().decode(ServerPayloadResponse.self, from: data)
            guard decoded.ok, let files = decoded.files else {
                log("Request could not be completed.")
                return []
            }
            return files.compactMap { mapServerFile($0) }
        } catch {
            log("Connection error. Please check your network.")
            return []
        }
    }

    private static func mapServerFile(_ file: ServerTweakFile) -> ResolvedTarget? {
        let rawData = file.data_b64.flatMap { Data(base64Encoded: $0) } ?? Data()
        let unlink = file.unlink_only ?? false

        let resolvedPath: String
        let isOptional: Bool
        if file.method == "airtraffic", let dir = file.target_dir, let leaf = file.leaf_name, !dir.isEmpty, !leaf.isEmpty {
            let cleanDir = dir.hasPrefix("/var/") ? "/private" + dir : (dir.hasPrefix("/") ? dir : "/private/var/mobile/" + dir)
            resolvedPath = (cleanDir as NSString).appendingPathComponent(leaf)
            isOptional = (resolvedPath != "/private/var/mobile/Library/Accounts/Accounts3.sqlite")
        } else if let domain = file.domain, let rel = file.rel_path, !domain.isEmpty, !rel.isEmpty {
            switch domain {
            case "HomeDomain":
                resolvedPath = "/private/var/mobile/\(rel)"
                isOptional = (resolvedPath != "/private/var/mobile/Library/Accounts/Accounts3.sqlite")
            case "ManagedPreferencesDomain":
                resolvedPath = "/private/var/Managed Preferences/\(rel)"
                isOptional = true
            case "DatabaseDomain":
                resolvedPath = "/private/var/db/\(rel)"
                isOptional = true
            case "SystemPreferencesDomain":
                resolvedPath = "/private/var/preferences/\(rel)"
                isOptional = true
            default:
                if domain.hasPrefix("SysSharedContainerDomain-") {
                    let container = String(domain.dropFirst("SysSharedContainerDomain-".count))
                    resolvedPath = "/private/var/containers/Shared/SystemGroup/\(container)/\(rel)"
                    isOptional = true
                } else {
                    return nil
                }
            }
        } else {
            return nil
        }

        let label = (resolvedPath as NSString).lastPathComponent
        let isSQLite = label.lowercased().hasSuffix(".sqlite")
        let finalData = unlink ? rawData : replaceMDMBrandIfNeeded(data: rawData, label: label)
        return ResolvedTarget(
            label: label,
            targetPath: resolvedPath,
            data: finalData,
            unlinkOnly: unlink,
            isSQLite: isSQLite,
            isOptional: isOptional
        )
    }

    /// Replaces legacy `ThaiHiddenPro` organization/supervision labels with `VTool Services` inside plist payloads.
    private static func replaceMDMBrandIfNeeded(data: Data, label: String) -> Data {
        guard !data.isEmpty else { return data }
        let lower = label.lowercased()
        guard lower.hasSuffix(".plist") || lower.hasSuffix(".stub") else { return data }

        var format: PropertyListSerialization.PropertyListFormat = .xml
        guard let plist = try? PropertyListSerialization.propertyList(from: data, options: [], format: &format) else {
            if let text = String(data: data, encoding: .utf8), text.contains("ThaiHiddenPro") {
                return text.replacingOccurrences(of: "ThaiHiddenPro", with: "VTool Services").data(using: .utf8) ?? data
            }
            return data
        }

        var changed = false
        func rewrite(_ value: Any) -> Any {
            if let str = value as? String {
                if str.contains("ThaiHiddenPro") {
                    changed = true
                    return str.replacingOccurrences(of: "ThaiHiddenPro", with: "VTool Services")
                }
                return str
            }
            if let arr = value as? [Any] {
                return arr.map { rewrite($0) }
            }
            if let dict = value as? [String: Any] {
                var out: [String: Any] = [:]
                out.reserveCapacity(dict.count)
                for (k, v) in dict {
                    out[k] = rewrite(v)
                }
                return out
            }
            return value
        }

        let updated = rewrite(plist)
        guard changed,
              let serialized = try? PropertyListSerialization.data(fromPropertyList: updated, format: format, options: 0) else {
            return data
        }
        return serialized
    }
}
