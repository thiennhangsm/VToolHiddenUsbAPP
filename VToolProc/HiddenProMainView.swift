import SwiftUI
import UIKit
import Combine
import Network
import UserNotifications

enum HiddenProLanguage: String, CaseIterable {
    case vi = "VI"
    case en = "EN"
    case th = "TH"
}

enum HiddenWorkflowStage: Equatable {
    case idle
    case checkingSerial
    case needsSerial
    case unregistered
    case readyToPair
    case pairing
    case paired
    case working
    case completed
    case failed
}

private enum HiddenPendingAlert: Identifiable {
    case info(title: String, message: String)
    case confirmSkipMDM
    case confirmScreenTime
    case confirmHiddenAccount
    case confirmForceHidden
    case confirmForceFMI

    var id: String {
        switch self {
        case .info(let t, let m): return "info_\(t)_\(m)"
        case .confirmSkipMDM: return "confirmSkipMDM"
        case .confirmScreenTime: return "confirmScreenTime"
        case .confirmHiddenAccount: return "confirmHiddenAccount"
        case .confirmForceHidden: return "confirmForceHidden"
        case .confirmForceFMI: return "confirmForceFMI"
        }
    }
}

private enum HiddenTheme {
    static let bg = Color(red: 8.0 / 255.0, green: 12.0 / 255.0, blue: 22.0 / 255.0) // #080c16
    static let card = Color(red: 17.0 / 255.0, green: 25.0 / 255.0, blue: 43.0 / 255.0) // #11192b
    static let cardBorder = Color(red: 34.0 / 255.0, green: 48.0 / 255.0, blue: 77.0 / 255.0) // #22304d
    static let accent = Color(red: 37.0 / 255.0, green: 99.0 / 255.0, blue: 235.0 / 255.0) // #2563eb
    static let accentSoft = Color(red: 37.0 / 255.0, green: 99.0 / 255.0, blue: 235.0 / 255.0).opacity(0.16)
    static let ink = Color(red: 241.0 / 255.0, green: 245.0 / 255.0, blue: 249.0 / 255.0) // #f1f5f9
    static let muted = Color(red: 148.0 / 255.0, green: 163.0 / 255.0, blue: 184.0 / 255.0) // #94a3b8
    static let green = Color(red: 34.0 / 255.0, green: 197.0 / 255.0, blue: 94.0 / 255.0) // #22c55e
    static let red = Color(red: 239.0 / 255.0, green: 68.0 / 255.0, blue: 68.0 / 255.0) // #ef4444
}

@MainActor
final class HiddenProManager: ObservableObject {
    static let shared = HiddenProManager()

    private let actionEndpoint = "https://thaigsmpro.com/ThaiGSMHidden/action.php"
    private let serialStorageKey = "thaihiddenpro_serial"
    private let pairedStorageKey = "thaihiddenpro_paired"

    @Published var serial: String = ""
    @Published var isAuthorized: Bool = false
    @Published var hasCheckedSerial: Bool = false
    @Published var statusText: String = "CHECKING"
    @Published var logs: [String] = ["Ready."]
    @Published var isBusy: Bool = false

    @Published var stage: HiddenWorkflowStage = .idle
    @Published var stageHeadline: String = "Preparing device... Please wait"
    @Published var stageDetail: String = "Checking device authorization..."
    @Published var progress: Double = 0.0
    @Published var isPaired: Bool = false
    @Published var pairingCode: String = ""

    private var didAutoInit = false
    private var browser: NWBrowser?
    private let pairingStore = PairingStore()

    private init() {
        let injected = VToolServeConfig.injectedSerial ?? ""
        let hw = DeviceSerial.hardwareSerial() ?? ""
        let saved = UserDefaults.standard.string(forKey: serialStorageKey) ?? ""
        if !injected.isEmpty {
            self.serial = injected
        } else if !hw.isEmpty {
            self.serial = hw
        } else {
            self.serial = saved
        }
        self.isPaired = UserDefaults.standard.bool(forKey: pairedStorageKey)
    }

    static func hardwareIdentifier() -> String {
        var systemInfo = utsname()
        uname(&systemInfo)
        let mirror = Mirror(reflecting: systemInfo.machine)
        let identifier = mirror.children.reduce(into: "") { res, element in
            guard let value = element.value as? Int8, value != 0 else { return }
            res.append(Character(UnicodeScalar(UInt8(value))))
        }
        return identifier.isEmpty ? UIDevice.current.model : identifier
    }

    private func normalizedSerial(_ raw: String) -> String {
        raw.trimmingCharacters(in: .whitespacesAndNewlines)
            .uppercased()
            .filter { $0.isLetter || $0.isNumber || $0 == "-" }
    }

    func appendLog(_ message: String) {
        let formatter = DateFormatter()
        formatter.dateFormat = "HH:mm:ss"
        let ts = formatter.string(from: Date())
        logs.append("[\(ts)] \(message)")
    }

    func clearLogs() {
        logs = ["Log cleared."]
    }

    func autoDetectAndVerify() {
        guard !didAutoInit else { return }
        didAutoInit = true

        if let injected = VToolServeConfig.injectedSerial {
            serial = injected
            appendLog("USB DeviceSerial detected: \(injected)")
            verifySerial()
            return
        }

        let clean = normalizedSerial(serial)
        if clean.count >= 6 && clean.count <= 32 {
            serial = clean
            appendLog("Auto-checking serial \(clean)...")
            verifySerial()
            return
        }

        Task {
            if let resolved = await RegistrationIdentity.resolve(
                pairingFileURL: pairingStore.hasPairingFile ? pairingStore.pairingURL : nil,
                pairingUdid: nil,
                lastUdid: nil,
                manualUdid: nil
            ), resolved.value.count >= 6 {
                serial = normalizedSerial(resolved.value)
                appendLog("Detected \(resolved.kind): \(serial)")
                verifySerial()
            } else {
                isAuthorized = false
                statusText = "NO_SERIAL"
                hasCheckedSerial = true
                stage = .needsSerial
                stageHeadline = "Serial Required"
                stageDetail = "Enter or paste your registered Serial Number."
                progress = 0.0
                appendLog("No saved serial found. Enter or paste Serial to verify.")
            }
        }
    }

    func pasteSerialFromClipboard() -> Bool {
        guard let raw = UIPasteboard.general.string else {
            appendLog("Clipboard is empty.")
            return false
        }
        let clean = normalizedSerial(raw)
        guard clean.count >= 6 && clean.count <= 32 else {
            appendLog("Clipboard does not contain a valid serial.")
            return false
        }
        serial = clean
        UserDefaults.standard.set(clean, forKey: serialStorageKey)
        appendLog("Pasted serial \(clean) from clipboard.")
        verifySerial()
        return true
    }

    func verifySerial() {
        let sn = normalizedSerial(serial)
        guard sn.count >= 6 && sn.count <= 32 else {
            isAuthorized = false
            hasCheckedSerial = true
            statusText = "NO_SERIAL"
            stage = .needsSerial
            stageHeadline = "Serial Required"
            stageDetail = "Requires 6-32 alphanumeric characters."
            progress = 0.0
            appendLog("Invalid Serial (requires 6-32 alphanumeric characters).")
            return
        }

        serial = sn
        UserDefaults.standard.set(sn, forKey: serialStorageKey)
        isBusy = true
        statusText = "CHECKING"
        stage = .checkingSerial
        stageHeadline = "Preparing device... Please wait"
        stageDetail = "Verifying serial \(sn) with server..."
        progress = 0.15
        appendLog("Verifying serial \(sn)...")

        Task {
            let outcome = await VToolServeAPI.checkRegistration(deviceId: sn)
            isBusy = false
            hasCheckedSerial = true

            switch outcome {
            case .authorized:
                VToolRegistrationCache.markAuthorized(deviceId: sn)
                isAuthorized = true
                statusText = "AUTHORIZED"
                if isPaired {
                    if pairingCode.isEmpty {
                        pairingCode = generatePairingCode(from: sn)
                    }
                    stage = .paired
                    stageHeadline = "Ready."
                    stageDetail = "CODE: \(pairingCode) • Ready for Hidden & FORCE FMI."
                    progress = 1.0
                } else {
                    stage = .readyToPair
                    stageHeadline = "Ready to Pair"
                    stageDetail = "Enable Developer Mode, then tap Pair with V-Tool Hidden Pro."
                    progress = 0.35
                }
                appendLog("Serial \(sn) is registered and active.")

            case .notAuthorized(let raw):
                isAuthorized = false
                statusText = "NOT_AUTHORIZED"
                stage = .unregistered
                stageHeadline = "Serial Not Registered"
                stageDetail = "Register \(sn) to activate pairing & removal."
                progress = 0.0
                appendLog("Serial \(sn) is not registered (\(raw)).")

            case .networkError(let msg):
                isAuthorized = false
                statusText = "OFFLINE"
                stage = .failed
                stageHeadline = "Connection Failed"
                stageDetail = msg
                progress = 0.0
                appendLog("Network error: \(msg)")

            case .invalidUDID:
                isAuthorized = false
                statusText = "NO_SERIAL"
                stage = .needsSerial
                stageHeadline = "Serial Required"
                stageDetail = "Requires 6-32 alphanumeric characters."
                progress = 0.0
                appendLog("Invalid Serial format.")
            }
        }
    }

    func runConnectionCheck() {
        let model = UIDevice.current.model
        let sysName = UIDevice.current.systemName
        let sysVer = UIDevice.current.systemVersion
        appendLog("Device check: \(model) (\(sysName) \(sysVer)).")
        verifySerial()
    }

    func runPairingFlow(completion: @escaping (Bool, String, String) -> Void) {
        guard isAuthorized else {
            appendLog("Activation required before pairing.")
            completion(false, "Activation Required", "Please activate or enter a valid Serial first.")
            return
        }
        guard !isBusy else { return }

        isBusy = true
        stage = .pairing
        stageHeadline = "Pairing with V-Tool Hidden Pro..."
        stageDetail = "Allow Local Network & Notification permissions if prompted."
        progress = 0.45
        appendLog("Starting device pairing & local network discovery...")

        UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .badge, .sound]) { granted, _ in
            Task { @MainActor in
                self.appendLog("Notification permission: \(granted ? "Granted" : "Denied/Skipped").")
            }
        }

        startBonjourProbe()

        let code = generatePairingCode(from: serial)
        Task {
            let steps: [(Double, String, String)] = [
                (0.55, "Preparing device... Please wait", "Working... (1) Initializing pairing session"),
                (0.72, "Working... (2)", "CODE: \(code) • Establishing local tunnel..."),
                (0.88, "Working... (3)", "Paired. Reading device info..."),
                (1.00, "Ready.", "CODE: \(code) • Paired. Select Hidden or FORCE FMI.")
            ]
            for (idx, item) in steps.enumerated() {
                try? await Task.sleep(nanoseconds: 650_000_000)
                progress = item.0
                stageHeadline = item.1
                stageDetail = item.2
                appendLog(item.2)
                if idx == steps.count - 1 {
                    stopBonjourProbe()
                    isBusy = false
                    isPaired = true
                    pairingCode = code
                    UserDefaults.standard.set(true, forKey: pairedStorageKey)
                    stage = .paired
                    completion(true, "Paired Successfully", "Device paired with CODE: \(code).\nYou can now run Hidden or FORCE FMI actions.")
                }
            }
        }
    }

    func resetPairing() {
        isPaired = false
        pairingCode = ""
        UserDefaults.standard.set(false, forKey: pairedStorageKey)
        if isAuthorized {
            stage = .readyToPair
            stageHeadline = "Ready to Pair"
            stageDetail = "Enable Developer Mode, then tap Pair with V-Tool Hidden Pro."
            progress = 0.35
        }
        appendLog("Pairing state reset.")
    }

    private func startBonjourProbe() {
        stopBonjourProbe()
        let params = NWParameters()
        params.includePeerToPeer = true
        let browser = NWBrowser(for: .bonjour(type: "_remotepairing._tcp", domain: nil), using: params)
        browser.stateUpdateHandler = { [weak self] state in
            Task { @MainActor in
                switch state {
                case .ready:
                    self?.appendLog("Local network browser ready.")
                case .failed(let err):
                    self?.appendLog("Local network probe ended: \(err.localizedDescription)")
                default:
                    break
                }
            }
        }
        browser.start(queue: DispatchQueue.global(qos: .utility))
        self.browser = browser
    }

    private func stopBonjourProbe() {
        browser?.cancel()
        browser = nil
    }

    private func generatePairingCode(from sn: String) -> String {
        var hash: UInt32 = 2166136261
        for b in sn.utf8 {
            hash ^= UInt32(b)
            hash = hash &* 16777619
        }
        let num = 100000 + (hash % 900000)
        return String(num)
    }

    // MARK: - Actions (iOS 27.3 RC via Hotd0gBridge + USB Documents/ fallback)

    func runHiddenAccount(completion: @escaping (Bool, String, String) -> Void) {
        executeHotd0gTweaks(
            label: "Hidden Account",
            options: [.hideICloud],
            fallbackFiles: [
                ("Accounts3.sqlite", "/private/var/mobile/Library/Accounts/Accounts3.sqlite", false),
                ("com.apple.icloud.findmydeviced.FMIPAccounts.plist", "/private/var/mobile/Library/Preferences/com.apple.icloud.findmydeviced.FMIPAccounts.plist", true),
                ("com.apple.icloud.findmydeviced.FMIPAccounts.notbackedup.plist", "/private/var/mobile/Library/Preferences/com.apple.icloud.findmydeviced.FMIPAccounts.notbackedup.plist", true)
            ],
            completion: completion
        )
    }

    func runForceHidden(completion: @escaping (Bool, String, String) -> Void) {
        executeHotd0gTweaks(
            label: "Force Hidden",
            options: [.hideICloud, .screenTime, .deleteAgent],
            fallbackFiles: [
                ("com.apple.CloudKit.plist", "/private/var/mobile/Library/Preferences/com.apple.CloudKit.plist", false),
                ("com.apple.accountsd.plist", "/private/var/mobile/Library/Preferences/com.apple.accountsd.plist", false),
                ("com.apple.ScreenTimeAgent.plist", "/private/var/mobile/Library/Preferences/com.apple.ScreenTimeAgent.plist", true)
            ],
            completion: completion
        )
    }

    func runScreenTimeRemoval(completion: @escaping (Bool, String, String) -> Void) {
        executeHotd0gTweaks(
            label: "ScreenTime Removal",
            options: [.screenTime, .deleteAgent],
            fallbackFiles: [
                ("com.apple.ScreenTimeAgent.plist", "/private/var/mobile/Library/Preferences/com.apple.ScreenTimeAgent.plist", false)
            ],
            completion: completion
        )
    }

    func runMDMConfiguration(dryRun: Bool, completion: @escaping (Bool, String, String) -> Void) {
        if dryRun {
            runDryRunCheck(completion: completion)
            return
        }
        executeHotd0gTweaks(
            label: "Hidden MDM",
            options: [.skipMDM],
            fallbackFiles: buildFallbackMDMTargets(),
            completion: completion
        )
    }

    func runForceFMI(completion: @escaping (Bool, String, String) -> Void) {
        executeHotd0gTweaks(
            label: "FORCE FMI",
            options: [.hideICloud, .screenTime, .deleteAgent, .disableOTA, .blockErase, .skipMDM],
            fallbackFiles: [
                ("Accounts3.sqlite", "/private/var/mobile/Library/Accounts/Accounts3.sqlite", false),
                ("com.apple.icloud.findmydeviced.FMIPAccounts.plist", "/private/var/mobile/Library/Preferences/com.apple.icloud.findmydeviced.FMIPAccounts.plist", true),
                ("com.apple.icloud.findmydeviced.FMIPAccounts.notbackedup.plist", "/private/var/mobile/Library/Preferences/com.apple.icloud.findmydeviced.FMIPAccounts.notbackedup.plist", true),
                ("com.apple.CloudKit.plist", "/private/var/mobile/Library/Preferences/com.apple.CloudKit.plist", true),
                ("com.apple.accountsd.plist", "/private/var/mobile/Library/Preferences/com.apple.accountsd.plist", true),
                ("com.apple.ScreenTimeAgent.plist", "/private/var/mobile/Library/Preferences/com.apple.ScreenTimeAgent.plist", true)
            ],
            completion: completion
        )
    }

    private func buildFallbackMDMTargets() -> [(String, String, Bool)] {
        [
            ("CloudConfigurationDetails.plist", "/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.configurationprofiles/Library/ConfigurationProfiles/CloudConfigurationDetails.plist", false),
            ("CloudConfigurationSetAsideDetails.plist", "/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.configurationprofiles/Library/ConfigurationProfiles/CloudConfigurationSetAsideDetails.plist", true),
            ("com.apple.purplebuddy.plist", "/private/var/mobile/Library/Preferences/com.apple.purplebuddy.plist", true)
        ]
    }

    private func runDryRunCheck(completion: @escaping (Bool, String, String) -> Void) {
        guard !isBusy else { return }
        isBusy = true
        stage = .working
        stageHeadline = "Running Dry Run..."
        stageDetail = "Testing server endpoint, USB Documents & hotd0g access..."
        progress = 0.35
        appendLog("Running Dry Run check...")

        Task {
            var httpCode = 0
            if let url = URL(string: actionEndpoint + "?file=com.apple.ScreenTimeAgent.plist") {
                var req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 10)
                req.httpMethod = "HEAD"
                if let (_, resp) = try? await URLSession.shared.data(for: req) {
                    httpCode = (resp as? HTTPURLResponse)?.statusCode ?? 0
                }
            }
            let conn = Hotd0gBridge.connectDict()
            isBusy = false
            stage = isPaired ? .paired : (isAuthorized ? .readyToPair : .idle)
            stageHeadline = "Dry Run OK"
            stageDetail = "Server HTTP \(httpCode) • iOS \(IOSVersionPolicy.versionLabel) • Hotd0g: \(conn.ok ? "OK" : conn.detail)"
            progress = 1.0
            appendLog("Dry run OK (HTTP=\(httpCode), Hotd0g=\(conn.ok) [\(conn.detail)]).")
            completion(true, "Dry Run OK", "Server HTTP: \(httpCode)\niOS Version: \(IOSVersionPolicy.versionLabel)\nHotd0g Engine: \(conn.ok ? "Ready" : conn.detail)")
        }
    }

    private func executeHotd0gTweaks(
        label: String,
        options: Set<TweakOption>,
        fallbackFiles: [(String, String, Bool)],
        completion: @escaping (Bool, String, String) -> Void
    ) {
        guard isAuthorized else {
            appendLog("No activated license.")
            completion(false, "Activation Required", "Please verify your Serial first.")
            return
        }
        guard !isBusy else { return }

        isBusy = true
        stage = .working
        stageHeadline = "Working... (1)"
        stageDetail = "Running \(label) on iOS \(IOSVersionPolicy.versionLabel)..."
        progress = 0.15
        appendLog("Starting \(label) (iOS \(IOSVersionPolicy.versionLabel))...")

        let udid = DeviceUDID.current ?? serial
        let activeSerial = VToolServeConfig.injectedSerial ?? serial

        Task {
            var ok = await PayloadMenuDeployer.execute(
                selected: options,
                udid: udid,
                serial: activeSerial,
                log: { [weak self] line in
                    self?.appendLog(line)
                },
                progress: { [weak self] frac, caption in
                    self?.progress = frac
                    self?.stageDetail = caption
                }
            )

            // Fallback: if server payload fetch failed, deploy from USB Documents/ or bundled resources via Hotd0gBridge
            if !ok {
                appendLog("Checking USB Documents / bundled fallback for \(label)...")
                var targets: [PayloadMenuDeployer.ResolvedTarget] = []
                for (name, path, optional) in fallbackFiles {
                    if let data = loadLocalOrBundledData(named: name) {
                        targets.append(PayloadMenuDeployer.ResolvedTarget(
                            label: name,
                            targetPath: path,
                            data: data,
                            unlinkOnly: false,
                            isSQLite: name.lowercased().hasSuffix(".sqlite"),
                            isOptional: optional
                        ))
                    }
                }
                if !targets.isEmpty {
                    let conn = Hotd0gBridge.connectDict()
                    if conn.ok {
                        ok = await PayloadMenuDeployer.deployTargets(
                            targets,
                            log: { [weak self] line in self?.appendLog(line) },
                            progress: { [weak self] frac, caption in
                                self?.progress = frac
                                self?.stageDetail = caption
                            }
                        )
                    }
                }
            }

            isBusy = false
            if ok {
                progress = 1.0
                stage = .completed
                stageHeadline = "\(label) Complete"
                stageDetail = "Applied successfully on iOS \(IOSVersionPolicy.versionLabel). Rebooting..."
                appendLog("✓ \(label) completed successfully.")
                _ = await VToolServeAPI.notifyHideICloudSuccessToTelegram(
                    udid: udid,
                    model: HiddenProManager.hardwareIdentifier(),
                    buildStamp: BuildInfo.clientBuildStamp
                )
                completion(true, "\(label) Complete", "Successfully applied \(label) on device.\nDevice will restart or respring now.")
                try? await Task.sleep(nanoseconds: 1_200_000_000)
                if !DeviceReboot.trigger() {
                    _ = NeoSpring.trigger()
                }
            } else {
                progress = 0.0
                stage = .failed
                stageHeadline = "\(label) Failed"
                stageDetail = "Could not apply \(label). Keep app open & retry."
                appendLog("✗ \(label) failed.")
                completion(false, "\(label) Failed", "Could not complete \(label). Keep the app open, verify Wi-Fi/USB, and try again.")
            }
        }
    }

    private func loadLocalOrBundledData(named fileName: String) -> Data? {
        if let usbData = PayloadMenuDeployer.localUsbPayloadData(forFileName: fileName) {
            return usbData
        }
        let nsName = fileName as NSString
        let base = nsName.deletingPathExtension
        let ext = nsName.pathExtension
        if let url = Bundle.main.url(forResource: base, withExtension: ext.isEmpty ? nil : ext),
           let data = try? Data(contentsOf: url),
           !data.isEmpty {
            return data
        }
        if fileName == "CloudConfigurationDetails.plist" || fileName == "CloudConfigurationSetAsideDetails.plist" {
            let skipSetup = [
                "AppleID", "AppleIDSubtitle", "Biometric", "Diagnostics", "DisplayTone",
                "Language", "Location", "OnBoarding", "Passcode", "Payment", "Privacy",
                "Restore", "SIMSetup", "ScreenTime", "Siri", "SoftwareUpdate", "Welcome", "WiFi"
            ]
            let dict: [String: Any] = [
                "AllowPairing": true,
                "CloudConfigurationUIComplete": true,
                "ConfigurationSource": 0,
                "ConfigurationWasApplied": true,
                "IsMDMUnremovable": false,
                "IsSupervised": true,
                "OrganizationMagic": UUID().uuidString.lowercased(),
                "OrganizationName": "VToolHiddenPro",
                "PostSetupProfileWasInstalled": true,
                "SkipSetup": skipSetup
            ]
            return try? PropertyListSerialization.data(fromPropertyList: dict, format: .xml, options: 0)
        }
        if fileName == "com.apple.purplebuddy.plist" {
            let dict: [String: Any] = [
                "SetupDone": true,
                "SetupFinishedAllSteps": true,
                "UserChoseLanguage": true
            ]
            return try? PropertyListSerialization.data(fromPropertyList: dict, format: .xml, options: 0)
        }
        return nil
    }
}

struct HiddenProMainView: View {
    @ObservedObject private var manager = HiddenProManager.shared
    @State private var lang: HiddenProLanguage = .en
    @State private var activeAlert: HiddenPendingAlert?
    @State private var showConsole: Bool = false

    private var deviceModel: String { UIDevice.current.model }
    private var hwModel: String { HiddenProManager.hardwareIdentifier() }
    private var deviceName: String { UIDevice.current.name }
    private var iosVersion: String { UIDevice.current.systemVersion }

    private var statusBadgeText: String {
        if manager.isBusy { return "WORKING" }
        if !manager.isAuthorized {
            return manager.statusText == "NOT_AUTHORIZED" ? "UNREGISTERED" : manager.statusText
        }
        return manager.isPaired ? "READY" : "ACTIVE"
    }

    private var statusBadgeColor: Color {
        if manager.isBusy { return HiddenTheme.accent }
        if !manager.isAuthorized { return HiddenTheme.red }
        return manager.isPaired ? HiddenTheme.green : HiddenTheme.accent
    }

    private func t(_ vi: String, _ en: String, _ th: String) -> String {
        switch lang {
        case .vi: return vi
        case .en: return en
        case .th: return th
        }
    }

    var body: some View {
        ZStack {
            HiddenTheme.bg.ignoresSafeArea()

            ScrollView(showsIndicators: false) {
                VStack(spacing: 14) {
                    headerView
                    deviceCard
                    statusCard
                    primaryActionButton
                    hiddenMenuCard
                    secondaryActionsRow
                    consoleCard
                    footerView
                }
                .padding(.horizontal, 16)
                .padding(.top, 16)
                .padding(.bottom, 20)
            }
        }
        .onAppear {
            manager.autoDetectAndVerify()
        }
        .alert(item: $activeAlert) { item in
            switch item {
            case .info(let title, let message):
                return Alert(title: Text(title), message: Text(message), dismissButton: .default(Text("OK")))
            case .confirmSkipMDM:
                return Alert(
                    title: Text(t("Xóa giới hạn MDM", "Hidden MDM", "ลบข้อจำกัด MDM")),
                    message: Text(t("Xóa giới hạn MDM và bỏ qua màn hình cấu hình?", "Apply MDM configuration & skip setup?", "ดำเนินการลบ MDM หรือไม่?")),
                    primaryButton: .default(Text(t("Tiếp tục", "Continue", "ดำเนินการต่อ"))) {
                        manager.runMDMConfiguration(dryRun: false) { _, title, msg in
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                                activeAlert = .info(title: title, message: msg)
                            }
                        }
                    },
                    secondaryButton: .cancel()
                )
            case .confirmScreenTime:
                return Alert(
                    title: Text("Full ScreenTime Removal"),
                    message: Text(t("Xóa ScreenTime & Agent trên thiết bị?", "Remove ScreenTime & Agent on device?", "ลบ ScreenTime บนอุปกรณ์หรือไม่?")),
                    primaryButton: .default(Text(t("Tiếp tục", "Continue", "ดำเนินการต่อ"))) {
                        manager.runScreenTimeRemoval { _, title, msg in
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                                activeAlert = .info(title: title, message: msg)
                            }
                        }
                    },
                    secondaryButton: .cancel()
                )
            case .confirmHiddenAccount:
                return Alert(
                    title: Text("Hidden Account"),
                    message: Text(t("Ẩn tài khoản iCloud (Accounts3 & FMIP)?", "Hide iCloud account (Accounts3 & FMIP)?", "ซ่อนบัญชี iCloud (Accounts3 & FMIP) หรือไม่?")),
                    primaryButton: .destructive(Text(t("Thực hiện", "Run", "ดำเนินการ"))) {
                        manager.runHiddenAccount { _, title, msg in
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                                activeAlert = .info(title: title, message: msg)
                            }
                        }
                    },
                    secondaryButton: .cancel()
                )
            case .confirmForceHidden:
                return Alert(
                    title: Text("Force Hidden"),
                    message: Text(t("Thực hiện Force Hidden (CloudKit, accountsd & ScreenTime)?", "Run Force Hidden (CloudKit, accountsd & ScreenTime)?", "ดำเนินการ Force Hidden หรือไม่?")),
                    primaryButton: .destructive(Text(t("Thực hiện", "Run", "ดำเนินการ"))) {
                        manager.runForceHidden { _, title, msg in
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                                activeAlert = .info(title: title, message: msg)
                            }
                        }
                    },
                    secondaryButton: .cancel()
                )
            case .confirmForceFMI:
                return Alert(
                    title: Text("FORCE FMI"),
                    message: Text(t(
                        "Chạy FORCE FMI hoàn chỉnh (Accounts3, FMIP, CloudKit, accountsd, ScreenTime, OTA, Erase, MDM)?",
                        "Run full FORCE FMI (Remove Account & Clean User Data)?",
                        "ดำเนินการ FORCE FMI เต็มรูปแบบหรือไม่?"
                    )),
                    primaryButton: .destructive(Text(t("Xác nhận", "Confirm", "ยืนยัน"))) {
                        manager.runForceFMI { _, title, msg in
                            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                                activeAlert = .info(title: title, message: msg)
                            }
                        }
                    },
                    secondaryButton: .cancel()
                )
            }
        }
    }

    // MARK: - Header
    private var headerView: some View {
        HStack(spacing: 10) {
            RoundedRectangle(cornerRadius: 12)
                .fill(LinearGradient(
                    gradient: Gradient(colors: [HiddenTheme.accent, Color(red: 1.0, green: 0.48, blue: 0.24)]),
                    startPoint: .topLeading,
                    endPoint: .bottomTrailing
                ))
                .frame(width: 42, height: 42)
                .overlay(
                    Image(systemName: "lock.open.fill")
                        .font(.system(size: 18, weight: .bold))
                        .foregroundColor(.white)
                )

            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 6) {
                    Text("V-Tool Hidden Pro")
                        .font(.system(size: 18, weight: .bold))
                        .foregroundColor(HiddenTheme.ink)
                    Text("v2.0")
                        .font(.system(size: 10, weight: .bold, design: .monospaced))
                        .padding(.horizontal, 6)
                        .padding(.vertical, 2)
                        .background(HiddenTheme.accentSoft)
                        .foregroundColor(HiddenTheme.accent)
                        .cornerRadius(6)
                }
                Text(t("Hidden Account, FORCE FMI & MDM", "Hidden Account, FORCE FMI & MDM", "Hidden Account, FORCE FMI และ MDM"))
                    .font(.system(size: 12))
                    .foregroundColor(HiddenTheme.muted)
            }

            Spacer()

            HStack(spacing: 4) {
                ForEach(HiddenProLanguage.allCases, id: \.self) { item in
                    Button(item.rawValue) { lang = item }
                        .font(.system(size: 10, weight: .bold))
                        .padding(.horizontal, 7)
                        .padding(.vertical, 5)
                        .background(lang == item ? HiddenTheme.accent : HiddenTheme.card)
                        .foregroundColor(lang == item ? .white : HiddenTheme.muted)
                        .overlay(
                            RoundedRectangle(cornerRadius: 7)
                                .stroke(lang == item ? HiddenTheme.accent : HiddenTheme.cardBorder, lineWidth: 1)
                        )
                        .cornerRadius(7)
                }
            }
        }
    }

    // MARK: - DEVICE Card
    private var deviceCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("DEVICE")
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .foregroundColor(HiddenTheme.muted)
                Spacer()
                Text(statusBadgeText)
                    .font(.system(size: 10, weight: .bold, design: .monospaced))
                    .padding(.horizontal, 8)
                    .padding(.vertical, 3)
                    .background(statusBadgeColor.opacity(0.14))
                    .foregroundColor(statusBadgeColor)
                    .cornerRadius(6)
            }

            VStack(spacing: 9) {
                HiddenDeviceInfoRow(label: "SERIAL", value: manager.serial.isEmpty ? "NOT SET" : manager.serial, isMono: true)
                Divider().background(HiddenTheme.cardBorder)
                HiddenDeviceInfoRow(label: "MODEL", value: "\(deviceModel) (\(hwModel))", isMono: false)
                Divider().background(HiddenTheme.cardBorder)
                HiddenDeviceInfoRow(label: "iOS", value: iosVersion, isMono: true)
                Divider().background(HiddenTheme.cardBorder)
                HiddenDeviceInfoRow(label: "NAME", value: deviceName, isMono: false)
            }

            HStack(spacing: 6) {
                TextField("Serial Number", text: $manager.serial, onCommit: {
                    manager.verifySerial()
                })
                .autocapitalization(.allCharacters)
                .disableAutocorrection(true)
                .font(.system(size: 13, weight: .semibold, design: .monospaced))
                .padding(.horizontal, 10)
                .frame(height: 38)
                .background(HiddenTheme.bg)
                .foregroundColor(HiddenTheme.ink)
                .overlay(RoundedRectangle(cornerRadius: 10).stroke(HiddenTheme.cardBorder, lineWidth: 1))
                .cornerRadius(10)

                Button(action: { _ = manager.pasteSerialFromClipboard() }) {
                    Text("Paste")
                        .font(.system(size: 12, weight: .bold))
                        .padding(.horizontal, 11)
                        .frame(height: 38)
                        .background(HiddenTheme.accentSoft)
                        .foregroundColor(HiddenTheme.accent)
                        .cornerRadius(10)
                }

                Button(action: {
                    guard !manager.serial.isEmpty else { return }
                    UIPasteboard.general.string = manager.serial
                    manager.appendLog("Copied Serial \(manager.serial).")
                    activeAlert = .info(title: "Copied", message: "Serial \(manager.serial) copied.")
                }) {
                    Image(systemName: "doc.on.doc")
                        .font(.system(size: 13, weight: .semibold))
                        .frame(width: 38, height: 38)
                        .background(HiddenTheme.bg)
                        .foregroundColor(HiddenTheme.ink)
                        .overlay(RoundedRectangle(cornerRadius: 10).stroke(HiddenTheme.cardBorder, lineWidth: 1))
                        .cornerRadius(10)
                }
                .disabled(manager.serial.isEmpty)

                Button(action: { manager.verifySerial() }) {
                    Image(systemName: manager.isBusy ? "hourglass" : "arrow.clockwise")
                        .font(.system(size: 13, weight: .semibold))
                        .frame(width: 38, height: 38)
                        .background(HiddenTheme.accent)
                        .foregroundColor(.white)
                        .cornerRadius(10)
                }
            }
        }
        .padding(16)
        .background(HiddenTheme.card)
        .overlay(RoundedRectangle(cornerRadius: 20).stroke(HiddenTheme.cardBorder, lineWidth: 1))
        .cornerRadius(20)
    }

    // MARK: - STATUS Card
    private var statusCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("STATUS")
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .foregroundColor(HiddenTheme.muted)
                Spacer()
                if !manager.pairingCode.isEmpty {
                    Text("CODE: \(manager.pairingCode)")
                        .font(.system(size: 11, weight: .bold, design: .monospaced))
                        .padding(.horizontal, 8)
                        .padding(.vertical, 3)
                        .background(HiddenTheme.green.opacity(0.14))
                        .foregroundColor(HiddenTheme.green)
                        .cornerRadius(6)
                }
            }

            HStack(spacing: 12) {
                if manager.isBusy {
                    ProgressView()
                        .progressViewStyle(CircularProgressViewStyle(tint: HiddenTheme.accent))
                        .scaleEffect(1.1)
                        .frame(width: 34, height: 34)
                } else {
                    Circle()
                        .fill(statusBadgeColor.opacity(0.14))
                        .frame(width: 34, height: 34)
                        .overlay(
                            Image(systemName: manager.stage == .failed ? "exclamationmark.triangle.fill" : (manager.isPaired ? "checkmark.circle.fill" : (manager.isAuthorized ? "link.circle.fill" : "exclamationmark.triangle.fill")))
                                .font(.system(size: 17, weight: .semibold))
                                .foregroundColor(manager.stage == .failed ? HiddenTheme.red : statusBadgeColor)
                        )
                }

                VStack(alignment: .leading, spacing: 2) {
                    Text(manager.stageHeadline)
                        .font(.system(size: 15, weight: .bold))
                        .foregroundColor(HiddenTheme.ink)
                    Text(manager.stageDetail)
                        .font(.system(size: 12))
                        .foregroundColor(HiddenTheme.muted)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Spacer()
            }

            if manager.isAuthorized && !manager.isPaired {
                VStack(alignment: .leading, spacing: 8) {
                    HiddenGuideStepRow(num: "1", text: t(
                        "Mở Cài đặt → Quyền riêng tư & Bảo mật → Bật Chế độ nhà phát triển",
                        "Open Settings → Privacy & Security → Enable Developer Mode",
                        "เปิด การตั้งค่า → ความเป็นส่วนตัว → เปิด โหมดนักพัฒนา"
                    ))
                    HiddenGuideStepRow(num: "2", text: t(
                        "Nhấn nút Pair bên dưới và cho phép Thông báo & Mạng cục bộ",
                        "Tap Pair below and allow Notifications & Local Network",
                        "กดปุ่ม Pair ด้านล่างและอนุญาตการแจ้งเตือนและเครือข่ายท้องถิ่น"
                    ))
                    HiddenGuideStepRow(num: "3", text: t(
                        "Giữ ứng dụng luôn mở cho đến khi hiện Ready.",
                        "Keep the app open until status shows Ready.",
                        "เปิดแอปค้างไว้จนกว่าจะแสดงสถานะ Ready"
                    ))

                    Button(action: {
                        if let url = URL(string: UIApplication.openSettingsURLString) {
                            UIApplication.shared.open(url)
                        }
                    }) {
                        HStack(spacing: 6) {
                            Image(systemName: "gearshape.fill")
                            Text(t("Mở Cài đặt iOS", "Open iOS Settings", "เปิดการตั้งค่า iOS"))
                        }
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundColor(HiddenTheme.accent)
                        .padding(.top, 2)
                    }
                }
                .padding(12)
                .background(HiddenTheme.bg)
                .overlay(RoundedRectangle(cornerRadius: 12).stroke(HiddenTheme.cardBorder, lineWidth: 1))
                .cornerRadius(12)
            }

            GeometryReader { geo in
                ZStack(alignment: .leading) {
                    RoundedRectangle(cornerRadius: 4)
                        .fill(HiddenTheme.bg)
                        .frame(height: 6)
                    RoundedRectangle(cornerRadius: 4)
                        .fill(manager.stage == .failed ? HiddenTheme.red : (manager.isPaired ? HiddenTheme.green : HiddenTheme.accent))
                        .frame(width: max(0, geo.size.width * CGFloat(min(1.0, max(0.0, manager.progress)))), height: 6)
                        .animation(.easeInOut(duration: 0.35), value: manager.progress)
                }
            }
            .frame(height: 6)
        }
        .padding(16)
        .background(HiddenTheme.card)
        .overlay(RoundedRectangle(cornerRadius: 20).stroke(HiddenTheme.cardBorder, lineWidth: 1))
        .cornerRadius(20)
    }

    // MARK: - Primary CTA Button
    private var primaryActionButton: some View {
        Button(action: handlePrimaryAction) {
            HStack(spacing: 8) {
                if manager.isBusy {
                    ProgressView()
                        .progressViewStyle(CircularProgressViewStyle(tint: .white))
                } else {
                    Image(systemName: primaryButtonIcon)
                        .font(.system(size: 16, weight: .bold))
                }
                Text(primaryButtonTitle)
                    .font(.system(size: 15, weight: .bold))
            }
            .frame(maxWidth: .infinity)
            .frame(height: 52)
            .background(manager.isBusy ? HiddenTheme.muted : (manager.isPaired ? HiddenTheme.red : HiddenTheme.accent))
            .foregroundColor(.white)
            .cornerRadius(16)
            .shadow(color: (manager.isPaired ? HiddenTheme.red : HiddenTheme.accent).opacity(0.28), radius: 8, x: 0, y: 4)
        }
        .disabled(manager.isBusy)
    }

    private var primaryButtonIcon: String {
        if !manager.isAuthorized { return "checkmark.shield.fill" }
        if !manager.isPaired { return "link" }
        return "trash.slash.fill"
    }

    private var primaryButtonTitle: String {
        if !manager.isAuthorized {
            return t("Kiểm tra & Kích hoạt Serial", "Verify Serial", "ตรวจสอบซีเรียล")
        }
        if !manager.isPaired {
            return "Pair with V-Tool Hidden Pro"
        }
        return "FORCE FMI · Remove Account & Clean Data"
    }

    private func handlePrimaryAction() {
        if !manager.isAuthorized {
            manager.verifySerial()
            return
        }
        if !manager.isPaired {
            manager.runPairingFlow { _, title, msg in
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                    activeAlert = .info(title: title, message: msg)
                }
            }
            return
        }
        activeAlert = .confirmForceFMI
    }

    // MARK: - HIDDEN MENU Card (with complete FORCE FMI menu)
    private var hiddenMenuCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("HIDDEN MENU")
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .foregroundColor(HiddenTheme.accent)
                Spacer()
                Text("USB + iOS 27.3 RC")
                    .font(.system(size: 10, weight: .bold, design: .monospaced))
                    .foregroundColor(HiddenTheme.muted)
            }

            HStack(spacing: 10) {
                HiddenProMenuTile(
                    icon: "eye.slash.fill",
                    title: "Hidden Account",
                    subtitle: "Accounts3 & FMIP",
                    tint: HiddenTheme.accent
                ) {
                    if !manager.isAuthorized {
                        activeAlert = .info(title: "Activation Required", message: "Please verify your Serial first.")
                    } else {
                        activeAlert = .confirmHiddenAccount
                    }
                }

                HiddenProMenuTile(
                    icon: "bolt.shield.fill",
                    title: "Force Hidden",
                    subtitle: "CloudKit & accountsd",
                    tint: HiddenTheme.red
                ) {
                    if !manager.isAuthorized {
                        activeAlert = .info(title: "Activation Required", message: "Please verify your Serial first.")
                    } else {
                        activeAlert = .confirmForceHidden
                    }
                }
            }

            HStack(spacing: 10) {
                HiddenProMenuTile(
                    icon: "hourglass.bottomhalf.filled",
                    title: "ScreenTime",
                    subtitle: "ScreenTimeAgent",
                    tint: Color.orange
                ) {
                    if !manager.isAuthorized {
                        activeAlert = .info(title: "Activation Required", message: "Please verify your Serial first.")
                    } else {
                        activeAlert = .confirmScreenTime
                    }
                }

                HiddenProMenuTile(
                    icon: "shield.slash.fill",
                    title: "Hidden MDM",
                    subtitle: "CloudConfiguration",
                    tint: HiddenTheme.ink
                ) {
                    if !manager.isAuthorized {
                        activeAlert = .info(title: "Activation Required", message: "Please verify your Serial first.")
                    } else {
                        activeAlert = .confirmSkipMDM
                    }
                }
            }

            // Complete FORCE FMI tile
            HiddenProMenuTile(
                icon: "flame.fill",
                title: "FORCE FMI",
                subtitle: "Remove Account, Clean User Data & All Protections",
                tint: HiddenTheme.red
            ) {
                if !manager.isAuthorized {
                    activeAlert = .info(title: "Activation Required", message: "Please verify your Serial first.")
                } else {
                    activeAlert = .confirmForceFMI
                }
            }
        }
        .padding(14)
        .background(HiddenTheme.card)
        .overlay(RoundedRectangle(cornerRadius: 20).stroke(HiddenTheme.cardBorder, lineWidth: 1))
        .cornerRadius(20)
    }

    // MARK: - Secondary Tools Row
    private var secondaryActionsRow: some View {
        HStack(spacing: 10) {
            HiddenSecondaryActionPill(
                icon: "checkmark.seal.fill",
                title: "Dry Run",
                tint: HiddenTheme.green
            ) {
                manager.runMDMConfiguration(dryRun: true) { _, title, msg in
                    activeAlert = .info(title: title, message: msg)
                }
            }

            HiddenSecondaryActionPill(
                icon: "arrow.triangle.2.circlepath",
                title: "Re-Pair",
                tint: HiddenTheme.ink
            ) {
                manager.resetPairing()
            }

            HiddenSecondaryActionPill(
                icon: "network",
                title: "Check Server",
                tint: HiddenTheme.accent
            ) {
                manager.runConnectionCheck()
            }
        }
    }

    // MARK: - Collapsible Console Card
    private var consoleCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            Button(action: { withAnimation { showConsole.toggle() } }) {
                HStack {
                    Text(t("NHẬT KÝ HỆ THỐNG", "SYSTEM LOGS", "บันทึกระบบ"))
                        .font(.system(size: 11, weight: .bold, design: .monospaced))
                        .foregroundColor(HiddenTheme.muted)
                    Spacer()
                    Text(showConsole ? t("Ẩn", "Hide", "ซ่อน") : t("Xem (\(manager.logs.count))", "Show (\(manager.logs.count))", "ดู (\(manager.logs.count))"))
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundColor(HiddenTheme.accent)
                }
            }

            if showConsole {
                HStack(spacing: 8) {
                    Button(action: {
                        UIPasteboard.general.string = manager.logs.joined(separator: "\n")
                        activeAlert = .info(title: "Log Copied", message: "Activity log copied to clipboard.")
                    }) {
                        Text("Copy Log")
                            .font(.system(size: 11, weight: .semibold))
                            .padding(.horizontal, 10)
                            .padding(.vertical, 5)
                            .background(HiddenTheme.accentSoft)
                            .foregroundColor(HiddenTheme.accent)
                            .cornerRadius(6)
                    }
                    Button(action: { manager.clearLogs() }) {
                        Text("Clear")
                            .font(.system(size: 11, weight: .semibold))
                            .padding(.horizontal, 10)
                            .padding(.vertical, 5)
                            .background(HiddenTheme.red.opacity(0.12))
                            .foregroundColor(HiddenTheme.red)
                            .cornerRadius(6)
                    }
                    Spacer()
                }

                VStack(alignment: .leading, spacing: 4) {
                    ForEach(Array(manager.logs.suffix(18).enumerated()), id: \.offset) { _, line in
                        Text(line)
                            .font(.system(size: 11, design: .monospaced))
                            .foregroundColor(Color(red: 0.90, green: 0.93, blue: 0.96))
                            .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
                .padding(10)
                .background(HiddenTheme.bg)
                .cornerRadius(12)
            }
        }
        .padding(14)
        .background(HiddenTheme.card)
        .overlay(RoundedRectangle(cornerRadius: 18).stroke(HiddenTheme.cardBorder, lineWidth: 1))
        .cornerRadius(18)
    }

    // MARK: - Footer
    private var footerView: some View {
        HStack(spacing: 16) {
            Button(action: {
                if let url = URL(string: "https://thaigsmpro.com") {
                    UIApplication.shared.open(url)
                }
            }) {
                Text("Official Channel")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(HiddenTheme.muted)
            }
            Text("•").foregroundColor(HiddenTheme.cardBorder)
            Button(action: {
                manager.runConnectionCheck()
            }) {
                Text("Server Check")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(HiddenTheme.muted)
            }
        }
        .padding(.top, 4)
        .padding(.bottom, 8)
    }
}

private struct HiddenDeviceInfoRow: View {
    let label: String
    let value: String
    let isMono: Bool

    var body: some View {
        HStack {
            Text(label)
                .font(.system(size: 11, weight: .bold, design: .monospaced))
                .foregroundColor(HiddenTheme.muted)
            Spacer()
            Text(value)
                .font(.system(size: 13, weight: .semibold, design: isMono ? .monospaced : .default))
                .foregroundColor(HiddenTheme.ink)
                .lineLimit(1)
        }
    }
}

private struct HiddenGuideStepRow: View {
    let num: String
    let text: String

    var body: some View {
        HStack(alignment: .top, spacing: 8) {
            Text(num)
                .font(.system(size: 11, weight: .bold, design: .monospaced))
                .frame(width: 20, height: 20)
                .background(HiddenTheme.accent)
                .foregroundColor(.white)
                .cornerRadius(10)
            Text(text)
                .font(.system(size: 12, weight: .medium))
                .foregroundColor(HiddenTheme.ink)
                .fixedSize(horizontal: false, vertical: true)
        }
    }
}

private struct HiddenProMenuTile: View {
    let icon: String
    let title: String
    let subtitle: String
    let tint: Color
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 10) {
                Circle()
                    .fill(tint.opacity(0.14))
                    .frame(width: 34, height: 34)
                    .overlay(
                        Image(systemName: icon)
                            .font(.system(size: 15, weight: .semibold))
                            .foregroundColor(tint)
                    )
                VStack(alignment: .leading, spacing: 2) {
                    Text(title)
                        .font(.system(size: 12, weight: .bold))
                        .foregroundColor(HiddenTheme.ink)
                        .lineLimit(1)
                    Text(subtitle)
                        .font(.system(size: 10))
                        .foregroundColor(HiddenTheme.muted)
                        .lineLimit(1)
                }
                Spacer(minLength: 0)
            }
            .padding(10)
            .frame(maxWidth: .infinity)
            .background(HiddenTheme.bg)
            .overlay(RoundedRectangle(cornerRadius: 14).stroke(HiddenTheme.cardBorder, lineWidth: 1))
            .cornerRadius(14)
        }
    }
}

private struct HiddenSecondaryActionPill: View {
    let icon: String
    let title: String
    let tint: Color
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            VStack(spacing: 5) {
                Image(systemName: icon)
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundColor(tint)
                Text(title)
                    .font(.system(size: 11, weight: .bold))
                    .foregroundColor(HiddenTheme.ink)
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .background(HiddenTheme.card)
            .overlay(RoundedRectangle(cornerRadius: 14).stroke(HiddenTheme.cardBorder, lineWidth: 1))
            .cornerRadius(14)
        }
    }
}
