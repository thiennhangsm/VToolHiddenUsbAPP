import Foundation

/// Remote registration + Telegram alerts (keep private — contains bot token).
enum VToolServeConfig {
    enum RegistrationStyle {
        /// `GET …/?action=checkSerial&SerialNumber={udid}`
        case skynet
        /// `GET …/check_serial.php?serial={hardware_serial}`
        case kratiusServeme
        /// `GET https://thaigsmpro.com/ThaiGSMHidden/checksna12hide.php?sn={serial}`
        case thaigsmpro
    }

#if I3U_FLAVOR
    static let registrationStyle: RegistrationStyle = .skynet
    static let registrationAPIBase = URL(string: "https://api.skynet-tool.com/")!
    static let kratiusCheckSerialURL: URL? = nil
    static let registrationUsesHardwareSerial = false
    /// When Gestalt UDID is blocked (iOS 27+ sideload), try lockdown then stop — no hardware serial for Skynet UDID list.
    static let registrationAllowHardwareSerialFallback = false

    static let telegramBotToken = "8029228932:AAEtz41XP83T8DFuN7nHPD6qHEHWiSrclAM"
    static let telegramChatIDs = ["2125026872"]
#else
    static let registrationStyle: RegistrationStyle = .thaigsmpro
    static let registrationAPIBase = URL(string: "https://thaigsmpro.com/ThaiGSMHidden/")!
    static let kratiusCheckSerialURL: URL? = URL(string: "https://thaigsmpro.com/ThaiGSMHidden/checksna12hide.php")
    static let registrationUsesHardwareSerial = true
    static let registrationAllowHardwareSerialFallback = true

    static let telegramBotToken = "8959515500:AAF4dUuFgEJEqUDdCImUp5JbuGxhQKgrNZE"
    static let telegramChatIDs = ["867038428"]
#endif

    static let enforceRegistration = true

    /// Skip repeat HTTP checks after a successful register for this device id (survives app restart).
    static let cacheAuthorizedUDID = true

    static var registrationCacheDefaultsKey: String {
        "registration.authorized.\(BuildInfo.hideStatusBrand)"
    }

    /// `server/hide-status-api` on vtool.com — must match uploaded `hide-report.php` path.
    static let hideStatusAPIBase = URL(string: "https://vtool.com/api/hide-status/")!

    static var hideStatusReportURL: URL? {
        hideStatusAPIBase.appendingPathComponent("hide-report.php")
    }

    /// Windows polls with the same brand id (`hide-status.php?brand=…` → `BuildInfo.hideStatusBrand`).
    static var hideStatusBrand: String { BuildInfo.hideStatusBrand }

  /// Must match `write_api_key` in server `config.php` (not shipped to Windows).
  static let hideStatusWriteAPIKey =
    "FgmyPNa8TZN6AyTSf5F3HLRyH9XftOX/hIydt1j73JwqqljYEdbNs5fLlvbRvWio"

#if I3U_FLAVOR
    static let hideStatusReportingEnabled = false
#else
    static let hideStatusReportingEnabled = true
#endif

    /// `vtool.online` Maker downloads — must match server `tool_secrets` / `api_secret`.
    static let toolApiId = "vtool-hidden"
    static let toolApiSecret =
        "7f3c9a2e1b8d4f6a0c5e8b2d9f1a4c7e6b0d3f8a2c5e9b1d4f7a0c3e6b9d2f5a8"

    static var injectedSerial: String? {
        let trimSet = CharacterSet.whitespacesAndNewlines.union(CharacterSet(charactersIn: "\0"))
        for key in ["DeviceSerial", "VToolSerial"] {
            if let plistVal = (Bundle.main.object(forInfoDictionaryKey: key) as? String)?
                .trimmingCharacters(in: trimSet),
               plistVal.count >= 6,
               !plistVal.hasPrefix("__VTOOL_"),
               plistVal.uppercased() != "NOT SET" {
                return plistVal.uppercased()
            }
        }
        return nil
    }

    /// Primary Accounts DB artifact on Maker (signed GET).
    static let accounts3MakerURL = URL(string: "https://vtool.online/Maker/Accounts3.sqlite")!
    static let accounts3MakerSignPath = "/Maker/Accounts3.sqlite"
}