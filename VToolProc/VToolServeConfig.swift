import Foundation

/// Remote registration + server notification relay (no secrets stored in IPA).
enum VToolServeConfig {
    private static let unveilMask: [UInt8] = [0x5A, 0x3C, 0x7E, 0x19, 0xA3, 0x4F, 0x81, 0xD2]

    private static func unveil(_ encoded: [UInt8]) -> String {
        let plain = encoded.enumerated().map { idx, byte in
            byte ^ unveilMask[idx % unveilMask.count]
        }
        return String(bytes: plain, encoding: .utf8) ?? ""
    }

    enum RegistrationStyle {
        /// `GET https://thaigsmpro.com/ThaiGSMHidden/checksna12hide.php?sn={serial}`
        case thaigsmpro
    }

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
    static var registrationCheckURL: URL? {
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
  static var hideStatusWriteAPIKey: String {
    unveil([28, 91, 19, 96, 243, 1, 224, 234, 14, 102, 48, 47, 226, 54, 213, 129, 60, 9, 56, 42, 235, 3, 211, 171, 18, 5, 38, 127, 215, 0, 217, 253, 50, 117, 7, 125, 215, 126, 235, 229, 105, 118, 9, 104, 210, 35, 235, 139, 31, 88, 28, 87, 208, 122, 231, 158, 54, 74, 28, 75, 213, 24, 232, 189])
  }

    static let hideStatusReportingEnabled = true

    /// `vtool.online` Maker downloads — must match server `tool_secrets` / `api_secret`.
    static let toolApiId = "vtool-hidden"
    static var toolApiSecret: String {
        unveil([109, 90, 77, 122, 154, 46, 179, 183, 107, 94, 70, 125, 151, 41, 183, 179, 106, 95, 75, 124, 155, 45, 179, 182, 99, 90, 79, 120, 151, 44, 182, 183, 108, 94, 78, 125, 144, 41, 185, 179, 104, 95, 75, 124, 154, 45, 176, 182, 110, 90, 73, 120, 147, 44, 178, 183, 108, 94, 71, 125, 145, 41, 180, 179, 98])
    }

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