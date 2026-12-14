# Handoff Note: Partial Setup (`kích hoạt 1 phần`) & USB/OTA Flow

## 1. Cơ chế xóa ScreenTime đưa về kích hoạt 1 phần
- **Nguyên tắc**:
  - Khi xóa **ScreenTime** / **Force FMI ON** (không chọn **Skip MDM**), sau khi xử lý `Accounts3.sqlite`, `FMIPAccounts`, `CloudKit`, `accountsd`, `ScreenTimeAgent` và `RMAdminStore`, app ghi `/private/var/mobile/Library/Preferences/com.apple.purplebuddy.plist` với:
    - `SetupDone = false`
    - `SetupFinishedAllSteps = false`
    - `UserChoseLanguage = true`
  - Khi chọn riêng **Skip MDM**, app vẫn ghi `SetupDone = true` và `SetupFinishedAllSteps = true` để bỏ qua Setup Assistant.

## 2. Vị trí code cần dùng lại cho IPA OTA
- [VToolProc/HiddenProMainView.swift](VToolProc/HiddenProMainView.swift):
  - `runForceFmiAction()`: chạy `[.hideICloud, .screenTime, .deleteAgent, .disableOTA, .blockErase]` (không kèm `.skipMDM`) rồi gọi `applyPartialActivationSetup(log:)`.
  - `handleUsbCommand(_:)`: khi nhận lệnh USB có `.screenTime` hoặc `.deleteAgent` mà không có `.skipMDM`, tự gọi `applyPartialActivationSetup(log:)`.
  - `applyPartialActivationSetup(log:)`: tạo `com.apple.purplebuddy.plist` (`SetupDone = false`, `SetupFinishedAllSteps = false`, `UserChoseLanguage = true`) và ghi qua `Hotd0gBridge` + `PayloadMenuDeployer.deployTargets(...)`.
- [VToolProc/PayloadMenuDeployer.swift](VToolProc/PayloadMenuDeployer.swift):
  - Đã đồng bộ `cleanAccounts3DatabaseInPlace` (SQLite3), `RMAdminStore` truncate, `forceFMIOff`, retry `Hotd0gBridge.connectDict()`, và hỗ trợ đọc payload từ `Documents/` (`localUsbPayloadData`, `deployTargets`).
- [VToolProc/VToolServeConfig.swift](VToolProc/VToolServeConfig.swift) & [VToolProc/VToolServeAPI.swift](VToolProc/VToolServeAPI.swift):
  - `injectedSerial` đọc cả `DeviceSerial` (do EXE chèn khi ký USB) và `VToolSerial`.
  - Retry HTTP 429/5xx khi kiểm tra serial.

## 3. Lưu ý từ test thực tế trên iOS 27.3 (`Build 24C65`)
- Trên máy test `00008030-000171980C7B802E` (`iPhone12,1`, iOS `27.3` `24C65`), log `Documents/vtool_usb.log` ghi nhận:
  - `VoiceShortcuts.xpc` (`CONTROL getVoiceShortcuts -> count=0 error=none`) kết nối được nhưng `resolveBookmarkData` trả `NSPOSIXErrorDomain 1`.
  - `/private/var/mobile/Library/Mobile Documents` trả `errno=2` (chưa bật iCloud Drive / `com~apple~CloudDocs` chưa tồn tại), dẫn tới `FPCarrier` không có `0x2070` FileProvider bookmark (`fpid=<none>`).
- Khi tích hợp sang **IPA OTA**, cần kiểm tra điều kiện môi trường (`Mobile Documents` / profile entitlements `VToolProc.entitlements`) trước khi thực thi `Hotd0gBridge`.
