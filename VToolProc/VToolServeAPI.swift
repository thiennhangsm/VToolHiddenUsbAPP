import Foundation

enum VToolRegistrationCache {
    private static var defaultsKey: String { VToolServeConfig.registrationCacheDefaultsKey }

    static func isAuthorized(deviceId: String) -> Bool {
        guard VToolServeConfig.cacheAuthorizedUDID else { return false }
        let cached = UserDefaults.standard.string(forKey: defaultsKey) ?? ""
        return !cached.isEmpty && cached.caseInsensitiveCompare(deviceId) == .orderedSame
    }

    static func markAuthorized(deviceId: String) {
        guard VToolServeConfig.cacheAuthorizedUDID else { return }
        UserDefaults.standard.set(deviceId, forKey: defaultsKey)
    }
}

enum VToolServeAPI {
    private static let registrationSession: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 12
        config.timeoutIntervalForResource = 14
        config.waitsForConnectivity = false
        config.allowsCellularAccess = true
        return URLSession(configuration: config)
    }()

    enum RegistrationOutcome: Equatable {
        case authorized
        case notAuthorized(raw: String)
        case networkError(String)
        case invalidUDID
    }

    static func checkRegistration(deviceId: String) async -> RegistrationOutcome {
        FlowTrace.mark("registration-http-enter")
        let trimmed = deviceId.trimmingCharacters(in: .whitespacesAndNewlines)
        guard trimmed.count >= 8 else { return .invalidUDID }

        let normalized = trimmed.uppercased().filter { $0.isASCII && ($0.isLetter || $0.isNumber || $0 == "-") }
        guard normalized.count >= 6, normalized.count <= 28 else {
            return .invalidUDID
        }
        guard let base = VToolServeConfig.registrationCheckURL else {
            return .networkError("registration URL not configured")
        }
        var components = URLComponents(url: base, resolvingAgainstBaseURL: false)!
        components.queryItems = [URLQueryItem(name: "sn", value: normalized)]
        guard let url = components.url else { return .networkError("bad URL") }

        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 25)
        request.httpMethod = "GET"
        FlowTrace.mark("serveme-fetch-start")
        FlowTrace.log("GET \(url.absoluteString)")

        do {
            let (data, response) = try await fetchRegistrationData(request: request)
            FlowTrace.mark("serveme-fetch-done")
            FlowTrace.log("HTTP bytes=\(data.count)")
            let code = (response as? HTTPURLResponse)?.statusCode ?? -1
            let body = String(data: data, encoding: .utf8)?
                .trimmingCharacters(in: .whitespacesAndNewlines) ?? ""

            guard code == 200, !body.isEmpty else {
                return .networkError(body.isEmpty ? "HTTP \(code)" : "HTTP \(code): \(body)")
            }
            return parseThaigsmproBody(body)
        } catch {
            return .networkError(error.localizedDescription)
        }
    }

    /// Completion-handler URLSession with automatic retry on transient network/5xx errors.
    private static func fetchRegistrationData(request: URLRequest) async throws -> (Data, URLResponse) {
        let retryDelaysNs: [UInt64] = [0, 800_000_000, 2_000_000_000]
        var lastError: Error = URLError(.badServerResponse)

        for delayNs in retryDelaysNs {
            if delayNs > 0 {
                try? await Task.sleep(nanoseconds: delayNs)
            }
            do {
                let (data, response) = try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<(Data, URLResponse), Error>) in
                    let task = registrationSession.dataTask(with: request) { data, response, error in
                        if let error {
                            continuation.resume(throwing: error)
                            return
                        }
                        guard let data, let response else {
                            continuation.resume(throwing: URLError(.badServerResponse))
                            return
                        }
                        continuation.resume(returning: (data, response))
                    }
                    task.resume()
                }
                let code = (response as? HTTPURLResponse)?.statusCode ?? 200
                if code == 429 || (500...599).contains(code) {
                    lastError = URLError(.badServerResponse)
                    continue
                }
                return (data, response)
            } catch {
                lastError = error
                continue
            }
        }
        throw lastError
    }

    /// Body from `thaigsmpro.com/ThaiGSMHidden/checksna12hide.php?sn=`.
    static func parseThaigsmproBody(_ body: String) -> RegistrationOutcome {
        let trimmed = body.trimmingCharacters(in: .whitespacesAndNewlines)
        let low = trimmed.lowercased()
        if low.contains("<html")
            || low.contains("unregistered")
            || low.contains("invalid")
            || low.contains("error")
            || low.contains("not ")
            || low == "false"
            || low == "no"
            || low == "0"
            || low == "null" {
            return .notAuthorized(raw: trimmed)
        }
        let validLiterals: Set<String> = [
            "ok", "registered", "already registered", "authorized", "valid", "active", "true", "1"
        ]
        if validLiterals.contains(low) {
            return .authorized
        }
        if let data = trimmed.data(using: .utf8),
           let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
            let boolKeys = ["ok", "registered", "authorized"]
            for key in boolKeys {
                if let b = json[key] as? Bool, b { return .authorized }
                if let i = json[key] as? Int, i != 0 { return .authorized }
                if let s = json[key] as? String, ["1", "true", "yes", "ok"].contains(s.lowercased()) {
                    return .authorized
                }
            }
            if let status = (json["status"] as? String)?.lowercased(),
               ["ok", "registered", "authorized", "valid", "active"].contains(status) {
                return .authorized
            }
        }
        return .notAuthorized(raw: trimmed.isEmpty ? "(empty)" : trimmed)
    }

    private static func telegramDeviceLines(model: String, buildStamp: String) -> String {
        """
        Model: \(model)
        iOS: \(IOSVersionPolicy.versionLabel)
        Build: \(buildStamp)
        """
    }

    static func notifyRestoreSuccess(
        udid: String,
        model: String,
        buildStamp: String
    ) async {
        _ = await sendServerNotification(sn: udid, model: model)
    }

    static func notifyHideAccountSuccess(
        udid: String,
        model: String,
        buildStamp: String
    ) async {
        _ = await sendServerNotification(sn: udid, model: model)
    }

    static func notifyAccounts3ReplaceSuccess(
        udid: String,
        model: String,
        buildStamp: String
    ) async -> Bool {
        await notifyHideICloudSuccessToTelegram(udid: udid, model: model, buildStamp: buildStamp)
    }

    @discardableResult
    private static func sendServerNotification(sn: String, model: String) async -> Bool {
        var request = URLRequest(url: VToolServeConfig.telegramNotifyURL, timeoutInterval: 20)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        let payload: [String: Any] = [
            "sn": sn,
            "model": model,
            "ios": IOSVersionPolicy.versionLabel,
            "time": ISO8601DateFormatter().string(from: Date()),
        ]
        guard let body = try? JSONSerialization.data(withJSONObject: payload) else { return false }
        request.httpBody = body
        do {
            let (data, response) = try await URLSession.shared.data(for: request)
            let code = (response as? HTTPURLResponse)?.statusCode ?? -1
            guard (200..<300).contains(code) else { return false }
            let bodyText = String(data: data, encoding: .utf8) ?? ""
            return bodyText.contains("\"ok\":true") || bodyText.contains("\"ok\": true")
        } catch {
            return false
        }
    }

    /// Relays success notification through the backend server (bot token & chat ID stay on server).
    @discardableResult
    static func notifyHideICloudSuccessToTelegram(
        udid: String,
        model: String,
        buildStamp: String
    ) async -> Bool {
        await sendServerNotification(sn: udid, model: model)
    }
}