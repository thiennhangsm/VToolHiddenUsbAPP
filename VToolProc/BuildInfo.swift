import Foundation

/// Shipped pipeline / IPA generation marker (must match `minimuxer_version()` suffix in Rust).
enum BuildInfo {
#if I3U_FLAVOR
    static let hideStatusBrand = "i3u"
    static let brandLogoAsset = "BrandLogoI3U"
    static let displayName = "i3U Tools Hidden"
    static let uiTagline = "PRO"
    static let uiTaglineTracking: CGFloat = 5
    static let bonjourPairingName = "i3U Tools Hidden"
    static let windowsDesktopTool = "i3U Tools Hidden"
    static let clientBuildStamp = "2025-12-12-i3u-hidden-1.3"
#elseif IKEYPRO_FLAVOR
    static let hideStatusBrand = "ikeypro"
    static let brandLogoAsset = "BrandLogoIKeypro"
    static let displayName = "iKeypro Hidden"
    static let uiTagline = "PRO"
    static let uiTaglineTracking: CGFloat = 5
    static let bonjourPairingName = "iKeypro Hidden"
    static let windowsDesktopTool = "iKeypro Hidden"
    static let clientBuildStamp = "2025-12-12-ikeypro-hidden-1.3"
#elseif IACTIVATOR_FLAVOR
    static let hideStatusBrand = "iactivator"
    static let brandLogoAsset = "BrandLogoIActivator"
    static let displayName = "i-Activator Hidden"
    static let uiTagline = "PRO"
    static let uiTaglineTracking: CGFloat = 4
    static let bonjourPairingName = "i-Activator Hidden"
    static let windowsDesktopTool = "i-Activator Hidden"
    static let clientBuildStamp = "2025-12-12-iactivator-hidden-1.3"
#else
    static let hideStatusBrand = "vtool"
    static let brandLogoAsset = "BrandLogoVTool"
    static let displayName = "V-Tool Hidden Pro"
    static let uiTagline = "PRO"
    static let uiTaglineTracking: CGFloat = 5
    static let bonjourPairingName = "V-Tool Hidden Pro"
    static let windowsDesktopTool = "V-Tool Hidden Pro"
    static let clientBuildStamp = "2025-12-13-vtool-1.0"
#endif

    /// File/trace crash UI — off for customer IPAs.
    static let showInternalDiagnostics = false

    /// On-screen log / copy log — off for Hide iCloud customer builds.
    static var showConsumerActivityLog: Bool { !useAccounts3LibraryReplace }

    static let releaseVersion = "1.0"
    static let minimumMajorOS = 26
    static let pipelineTag = "ios26-27-accounts3-bundled-hotd0g-2025-12"
    static var restorePipelineID: String { pipelineTag }
    static let minimuxerPackageVersion = "0.2.0"

    /// On-device Accounts3.sqlite via hotd0g (no VPN / MobileBackup2).
    static let useAccounts3LibraryReplace = true

    /// `VToolProc/Accounts3.sqlite` copied into IPA at build time — no vtool.online download on device.
    static let bundlesAccounts3SQLite = true

    /// Registration uses Serial for thaigsmpro.com (`checksna12hide.php?sn=`).
    static var registrationPrefersUDID: Bool { false }

    /// Manual respring button after success (auto respring looked like an instant crash).
    static let respringAfterAccounts3Replace = false

    static let deferHideBackupRestore = true
    static let bundlesPrebuiltHideBackup = false
    static let hybridLiveFMIThenRestore = false
    static let attemptLiveFMIAtHideStart = false
    static let allowsWifiOnlyHide = true
    static let useLiveFMIPlistEdit = true
    static let worseQueryAppGroup = "group.com.vtool.hidden"
    static let patchFMIInHideBackup = false
    static let skipPreRestoreSessionProbe = true

    static var windowsPairingTool: String { "\(windowsDesktopTool) \(releaseVersion) (Windows)" }

    static let exportHealthLine =
        "Export health: lockdown=True has_rppairing=True udid_match=True"

    static var backupDownloadURL: URL? { nil }

    static var localNetworkUsageDescription: String {
        "\(displayName) publishes an iOS wireless pairing service on the local network so this iPhone can pair with itself for Hide and backup restore."
    }

    static var localNetworkPairingExplanation: String { localNetworkUsageDescription }

    static var meetsMinimumOS: Bool {
        ProcessInfo.processInfo.operatingSystemVersion.majorVersion >= minimumMajorOS
    }

    static var supportsNexaWirelessSelfPair: Bool {
        IOSVersionPolicy.supportsFullHide
    }

    static var requiresUsbVToolPairingFile: Bool {
        IOSVersionPolicy.isLegacyBestEffortHide
    }

    static var toolApiUserAgent: String {
        "\(displayName)/\(releaseVersion) (iOS)"
    }

    static var pairingModeLabel: String {
        if useAccounts3LibraryReplace {
            return "\(releaseVersion) · Hide iCloud"
        }
        if deferHideBackupRestore {
            return "\(releaseVersion) · Hide Account (FMI)"
        }
        return supportsNexaWirelessSelfPair ? "\(releaseVersion) · iOS 27.2+ Hide" : "\(releaseVersion) · legacy best-effort"
    }

    static var primaryActionTitle: String {
        if useAccounts3LibraryReplace { return "Hide iCloud" }
        return deferHideBackupRestore ? "Hide Account" : "Hide"
    }

    static var headerTitle: String {
        "\(displayName) \(releaseVersion)"
    }
}