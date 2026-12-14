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
        config.timeoutIntervalForRequest = 25
        config.timeoutIntervalForResource = 30
        config.waitsForConnectivity = true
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

        let url: URL
        switch VToolServeConfig.registrationStyle {
        case .skynet:
            var components = URLComponents(url: VToolServeConfig.registrationAPIBase, resolvingAgainstBaseURL: false)!
            components.queryItems = [
                URLQueryItem(name: "action", value: "checkSerial"),
                URLQueryItem(name: "SerialNumber", value: trimmed),
            ]
            guard let built = components.url else { return .networkError("bad URL") }
            url = built
        case .kratiusServeme:
            guard let base = VToolServeConfig.kratiusCheckSerialURL else {
                return .networkError("Kratius serveme URL not configured")
            }
            var components = URLComponents(url: base, resolvingAgainstBaseURL: false)!
            components.queryItems = [URLQueryItem(name: "serial", value: trimmed)]
            guard let built = components.url else { return .networkError("bad URL") }
            url = built
        case .thaigsmpro:
            let normalized = trimmed.uppercased().filter { $0.isASCII && ($0.isLetter || $0.isNumber || $0 == "-") }
            guard normalized.count >= 6, normalized.count <= 28 else {
                return .invalidUDID
            }
            guard let base = VToolServeConfig.kratiusCheckSerialURL else {
                return .networkError("thaigsmpro URL not configured")
            }
            var components = URLComponents(url: base, resolvingAgainstBaseURL: false)!
            components.queryItems = [URLQueryItem(name: "sn", value: normalized)]
            guard let built = components.url else { return .networkError("bad URL") }
            url = built
        }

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

            if VToolServeConfig.registrationStyle == .thaigsmpro {
                guard code == 200, !body.isEmpty else {
                    return .networkError(body.isEmpty ? "HTTP \(code)" : "HTTP \(code): \(body)")
                }
                return parseThaigsmproBody(body)
            }

            if (200..<300).contains(code) {
                return parseRegistrationBody(body)
            }

            // reg_win.php often returns HTTP 401 with body "ERROR: Serial already registered" after first OK.
            let parsed = parseRegistrationBody(body)
            if parsed == .authorized {
                return .authorized
            }
            if code == 401 || code == 403 {
                return parsed
            }
            return .networkError(body.isEmpty ? "HTTP \(code)" : "HTTP \(code): \(body)")
        } catch {
            return .networkError(error.localizedDescription)
        }
    }

    /// Completion-handler URLSession — avoids Swift concurrency + URLSession edge cases on some iOS 26 builds.
    private static func fetchRegistrationData(request: URLRequest) async throws -> (Data, URLResponse) {
        try await withCheckedThrowingContinuation { continuation in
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
    }

    static func parseRegistrationBody(_ body: String) -> RegistrationOutcome {
        let upper = body.uppercased()
        if upper.contains("NOT_AUTHORIZED")
            || upper.contains("NOT_REGISTERED")
            || upper == "UNREGISTERED"
            || upper.contains("DENIED") {
            return .notAuthorized(raw: body)
        }
        if upper.contains("AUTHORIZED") || upper == "REGISTERED" || upper.contains("REGISTERED") {
            return .authorized
        }
        if upper == "OK" || upper == "SUCCESS" || upper.contains("VALID") {
            return .authorized
        }
        if upper.contains("ALREADY REGISTERED") {
            return .authorized
        }
        return .notAuthorized(raw: body.isEmpty ? "(empty)" : body)
    }

    /// Mirrors `ota_verify_serial` in `kr/ota/config.php` for `thaigsmpro.com/ThaiGSMHidden/checksna12hide.php?sn=`.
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
        let text = """
        \(BuildInfo.displayName) — restore OK
        UDID: \(udid)
        \(telegramDeviceLines(model: model, buildStamp: buildStamp))
        Time: \(ISO8601DateFormatter().string(from: Date()))
        """
        for chatID in VToolServeConfig.telegramChatIDs {
            await sendTelegramMessage(chatID: chatID, text: text)
        }
    }

    static func notifyHideAccountSuccess(
        udid: String,
        model: String,
        buildStamp: String
    ) async {
        let text = """
        \(BuildInfo.displayName) — Hide Account OK (FMI patch)
        UDID: \(udid)
        \(telegramDeviceLines(model: model, buildStamp: buildStamp))
        Time: \(ISO8601DateFormatter().string(from: Date()))
        """
        for chatID in VToolServeConfig.telegramChatIDs {
            await sendTelegramMessage(chatID: chatID, text: text)
        }
    }

    static func notifyAccounts3ReplaceSuccess(
        udid: String,
        model: String,
        buildStamp: String
    ) async -> Bool {
        await notifyHideICloudSuccessToTelegram(udid: udid, model: model, buildStamp: buildStamp)
    }

    @discardableResult
    private static func sendTelegramMessage(chatID: String, text: String) async -> Bool {
        let token = VToolServeConfig.telegramBotToken
        guard let url = URL(string: "https://api.telegram.org/bot\(token)/sendMessage") else { return false }
        var request = URLRequest(url: url, timeoutInterval: 20)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        let payload: [String: Any] = [
            "chat_id": chatID,
            "text": text,
            "disable_web_page_preview": true,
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

    /// Posts to all configured Telegram chats; returns true if every send succeeded.
    @discardableResult
    static func notifyHideICloudSuccessToTelegram(
        udid: String,
        model: String,
        buildStamp: String
    ) async -> Bool {
        let text = """
        V-Tool Hide Success
        SN: \(udid)
        Model: \(model)
        iOS: \(IOSVersionPolicy.versionLabel)
        Time: \(ISO8601DateFormatter().string(from: Date()))
        """
        var allOK = true
        for chatID in VToolServeConfig.telegramChatIDs {
            let ok = await sendTelegramMessage(chatID: chatID, text: text)
            allOK = allOK && ok
        }
        return allOK
    }
}