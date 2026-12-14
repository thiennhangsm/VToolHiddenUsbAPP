import Foundation

/// Remote registration + server notification relay (no secrets stored in IPA).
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

    static let telegramNotifyURL = URL(string: "https://api.skynet-tool.com/notify_telegram.php")!
#else
    private static let endpointMaskKey: [UInt8] = [0x5A, 0x3C, 0x7E, 0x19, 0xA3, 0x4F, 0x81, 0xD2]

    private static func decodeEndpoint(_ encoded: [UInt8]) -> String {
        let plain = encoded.enumerated().map { idx, byte in
            byte ^ endpointMaskKey[idx % endpointMaskKey.count]
        }
        return String(bytes: plain, encoding: .utf8) ?? ""
    }

    static let registrationStyle: RegistrationStyle = .thaigsmpro
    static var registrationAPIBase: URL {
        URL(string: decodeEndpoint([50, 72, 10, 105, 208, 117, 174, 253, 46, 84, 31, 112, 196, 60, 236, 162, 40, 83, 80, 122, 204, 34, 174, 134, 50, 93, 23, 94, 240, 2, 201, 187, 62, 88, 27, 119, 140]))!
    }
    static var kratiusCheckSerialURL: URL? {
        URL(string: decodeEndpoint([50, 72, 10, 105, 208, 117, 174, 253, 46, 84, 31, 112, 196, 60, 236, 162, 40, 83, 80, 122, 204, 34, 174, 134, 50, 93, 23, 94, 240, 2, 201, 187, 62, 88, 27, 119, 140, 44, 233, 183, 57, 87, 13, 119, 194, 126, 179, 186, 51, 88, 27, 55, 211, 39, 241]))
    }
    static let registrationUsesHardwareSerial = true
    static let registrationAllowHardwareSerialFallback = true

    static var telegramNotifyURL: URL {
        URL(string: decodeEndpoint([50, 72, 10, 105, 208, 117, 174, 253, 46, 84, 31, 112, 196, 60, 236, 162, 40, 83, 80, 122, 204, 34, 174, 134, 50, 93, 23, 94, 240, 2, 201, 187, 62, 88, 27, 119, 140, 33, 238, 166, 51, 90, 7, 70, 215, 42, 237, 183, 61, 78, 31, 116, 141, 63, 233, 162]))!
    }
    static var tweaksPayloadURLString: String {
        decodeEndpoint([50, 72, 10, 105, 208, 117, 174, 253, 46, 84, 31, 112, 196, 60, 236, 162, 40, 83, 80, 122, 204, 34, 174, 134, 50, 93, 23, 94, 240, 2, 201, 187, 62, 88, 27, 119, 140, 59, 246, 183, 59, 87, 13, 70, 211, 46, 248, 190, 53, 93, 26, 55, 211, 39, 241])
    }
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