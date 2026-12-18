import SwiftUI

@main
struct VToolProcApp: App {
    init() {
        if vt_boot() != 0 {
            _exit(0)
        }
        if BuildInfo.showInternalDiagnostics {
            FlowTrace.installCrashMarkers()
            FlowTrace.mark("app-init")
        }
        BuildInfo.bonjourPairingName.withCString { minimuxer_set_rp_host_label($0) }
        MinimuxerBridge.pinCriticalFFISymbols()
        if BuildInfo.showInternalDiagnostics {
            FlowTrace.mark("app-init-done")
        }
    }

    var body: some Scene {
        WindowGroup {
            HiddenProMainView()
        }
    }
}
