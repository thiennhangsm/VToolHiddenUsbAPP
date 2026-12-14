#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#include <objidl.h>
#include <gdiplus.h>
#include "protect.hpp"

#include "app.hpp"
#include "autosign.hpp"
#include "device.hpp"
#include "notify.hpp"
#include "obf.hpp"
#include "tweaks.hpp"
#include "util.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")

namespace {

enum ControlId {
    ID_BTN_COPY_SN = 201,
    ID_BTN_COPY_UDID = 202,
    ID_BTN_REFRESH = 203,

    ID_COMBO_BUNDLE = 301,
    ID_BTN_AUTO_INSTALL = 302,
    ID_BTN_CANCEL_PAY = 303,
    ID_BTN_COPY_MEMO = 304,
    ID_CHK_TEST_BYPASS = 305,

    ID_CHK_HIDE_ICLOUD = 401,
    ID_CHK_SKIP_MDM = 402,
    ID_CHK_DEL_ST = 403,
    ID_CHK_DIS_ST = 404,
    ID_CHK_BLOCK_ERASE = 405,
    ID_CHK_DIS_OTA = 406,
    ID_BTN_SELECT_ALL = 407,
    ID_BTN_UNCHECK_ALL = 408,
    ID_BTN_APPLY_TWEAKS = 409,
    ID_BTN_REMOVE_TWEAKS = 410,
    ID_BTN_HIDDEN_ST = 411,
    ID_BTN_OTA_ICLOUD = 412,
    ID_BTN_REBOOT_DEV = 413,
    ID_BTN_SHUTDOWN_DEV = 414,
    ID_BTN_REPAIR_USB = 415,
    ID_BTN_GUIDE = 416,

    ID_EDIT_LOG = 501,
    ID_BTN_COPY_LOG = 502,
    ID_BTN_CLEAR_LOG = 503
};

enum class BtnStyle { Secondary, Primary, Success, Warning, Danger };

constexpr UINT WM_APP_LOG = WM_APP + 1;
constexpr UINT WM_APP_FLOW = WM_APP + 2;
constexpr UINT WM_APP_DEVICE = WM_APP + 3;
constexpr UINT WM_APP_TWEAKS = WM_APP + 4;
constexpr UINT WM_APP_SUPPORT_ALERT = WM_APP + 6;
constexpr UINT WM_APP_TWEAKS_DONE = WM_APP + 7;
constexpr UINT_PTR TIMER_DEVICE_POLL = 1;
constexpr UINT_PTR TIMER_INIT_POLL = 2;
constexpr UINT_PTR TIMER_ANIM = 3;
float g_animPhase = 0.f;

HWND g_hwnd = nullptr;
int g_activeTab = 0; // 0=Sign, 1=Tweaks, 2=Console
HFONT g_fontUi = nullptr;
HFONT g_fontMono = nullptr;
HBRUSH g_bgBrush = nullptr;
HBRUSH g_cardBrush = nullptr;
HBRUSH g_consoleBrush = nullptr;
Gdiplus::Image* g_logoImg = nullptr;
std::map<int, BtnStyle> g_btnStyles;

std::mutex g_devMtx;
std::atomic<bool> g_pollInFlight{false};
bool g_devConnected = false;
ng::Device g_devInfo;
enum class LicenseState { Unknown, Checking, Registered, Unregistered };
LicenseState g_licState = LicenseState::Unknown;
std::string g_licCheckedSn;
enum class SupportState { Unknown, Checking, Supported, NotSupported };
SupportState g_supportState = SupportState::Unknown;
std::string g_supportReason;
std::string g_supportCheckedUdid;
std::string g_supportAlertedUdid;
std::atomic<bool> g_manualSupportPopup{false};

HWND g_comboBundle = nullptr;
HWND g_btnAutoInstall = nullptr;
HWND g_btnCancelPay = nullptr;
HWND g_btnCopyMemo = nullptr;
HWND g_chkTestBypass = nullptr;

bool g_tweakStates[6]{false, false, true, true, false, true};
HWND g_btnApplyTweaks = nullptr;
HWND g_btnRemoveTweaks = nullptr;
HWND g_btnGuide = nullptr;

HWND g_btnCopySn = nullptr;
HWND g_btnCopyUdid = nullptr;
HWND g_btnRefresh = nullptr;

HWND g_editLog = nullptr;
HWND g_btnCopyLog = nullptr;
HWND g_btnClearLog = nullptr;
std::mutex g_logBufMtx;
std::wstring g_logText;
std::wstring g_lastLogLine;
int g_logCount = 0;
bool g_showLogOverlay = false;

bool g_disclaimerVisible = true;
bool g_alertVisible = false;
bool g_alertWarning = true;
std::wstring g_alertTitle;
std::wstring g_alertMessage;

std::mutex g_tweaksMtx;
std::atomic<bool> g_tweaksBusy{false};
std::wstring g_tweaksStatus = L"Ready to start.";
int g_tweaksProgress = 0;
bool g_tweaksError = false;
int g_tweaksMode = 0;   // 0=None, 1=Start Process, 2=Restore Default
int g_tweaksResult = 0; // 0=Idle/Running, 1=Done, 2=Error

void SetTweaksStatus(const std::wstring& s, bool isErr = false, int progress = -1) {
    {
        std::lock_guard<std::mutex> lk(g_tweaksMtx);
        g_tweaksStatus = s;
        g_tweaksError = isErr;
        if (progress >= 0) g_tweaksProgress = progress;
    }
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS, 0, 0);
}

static std::string SanitizeLogLine(const std::string& raw) {
    if (raw.find("[mb2]") != std::string::npos ||
        raw.find("backup created at:") != std::string::npos ||
        raw.find("Manifest.") != std::string::npos ||
        raw.find("Status.plist") != std::string::npos ||
        raw.find("Info.plist") != std::string::npos ||
        raw.find("mobilebackup2") != std::string::npos ||
        raw.find("[atc]") != std::string::npos ||
        raw.find("AirTraffic") != std::string::npos ||
        raw.find("airlift") != std::string::npos ||
        raw.find("/var/") != std::string::npos ||
        raw.find(".sqlite") != std::string::npos ||
        raw.find(".plist") != std::string::npos ||
        raw.find("unlink") != std::string::npos ||
        raw.find("stage=") != std::string::npos ||
        raw.find("diagnostics_relay") != std::string::npos ||
        raw.find(".p12") != std::string::npos ||
        raw.find(".mobileprovision") != std::string::npos ||
        raw.find(":\\") != std::string::npos) {
        if (raw.find("Restarting") != std::string::npos) return "[i] Restarting device...";
        if (raw.find("AirTraffic deploy failed") != std::string::npos) return raw;
        if (raw.find("[atc]") != std::string::npos && raw.find("-> OK") == std::string::npos && raw.find("syncing ") == std::string::npos) return raw;
        return "[i] Applying configuration to device...";
    }
    std::string s = raw;
    auto repl = [&](const std::string& from, const std::string& to) {
        size_t p = 0;
        while ((p = s.find(from, p)) != std::string::npos) {
            s.replace(p, from.size(), to);
            p += to.size();
        }
    };
    repl("mobilebackup2", "USB engine");
    repl("system-domain", "configuration");
    repl("ThaiHiddenPro.ipa", "app package");
    repl(".ipa", " package");
    repl("zsign.exe", "signing engine");
    repl("zsign", "signing engine");
    repl(OBF("autosign_pay.php"), "server");
    repl(OBF("tweaks_payload.php"), "server");
    repl(OBF("thaigsmpro.com"), "server");
    repl("installation_proxy", "device installer");
    repl("PublicStaging/thp_pkg.ipa", "device staging");
    repl("AFC", "USB");
    return s;
}

void AppendLog(const std::string& msg) {
    // Update live Tweaks percentage automatically from engine events
    if (g_tweaksBusy.load()) {
        if (msg.find("Fetching tweak payload") != std::string::npos) {
            SetTweaksStatus(L"Connecting to server...", false, 20);
        } else if (msg.find("Downloaded") != std::string::npos && msg.find("payload") != std::string::npos) {
            SetTweaksStatus(L"Downloading configuration...", false, 38);
        } else if (msg.find("using bundled IPA payloads") != std::string::npos) {
            SetTweaksStatus(L"Initializing USB session...", false, 45);
        } else if (msg.find("Waiting for VTool USB") != std::string::npos) {
            SetTweaksStatus(L"Waiting for VTool USB on device...", false, 52);
        } else if (msg.find("[usb-wait]") != std::string::npos) {
            std::lock_guard<std::mutex> lk(g_tweaksMtx);
            if (g_tweaksProgress < 52) g_tweaksProgress = 52;
            else if (g_tweaksProgress < 92) g_tweaksProgress += 2;
            g_tweaksStatus = L"Applying selected data...";
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS, 0, 0);
        } else if (msg.find("VTool USB apply succeeded") != std::string::npos) {
            SetTweaksStatus(L"Finalizing and rebooting device...", false, 95);
        } else if (msg.find("Applying") != std::string::npos) {
            SetTweaksStatus(L"Preparing device...", false, 52);
        } else if (msg.find("[mb2]") != std::string::npos) {
            std::lock_guard<std::mutex> lk(g_tweaksMtx);
            if (g_tweaksProgress < 86) g_tweaksProgress += 4;
            g_tweaksStatus = L"Applying configuration...";
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS, 0, 0);
        } else if (msg.find("restore error -45") != std::string::npos || msg.find("MBErrorDomain/211") != std::string::npos) {
            SetTweaksStatus(L"Find My iPhone must be disabled for this module.", true, 0);
        } else if (msg.find("Serial not registered") != std::string::npos) {
            SetTweaksStatus(L"Serial number is not registered.", true, 0);
        } else if (msg.find("AMDeviceStartSession failed") != std::string::npos) {
            SetTweaksStatus(L"Please unlock device and tap Trust.", true, 0);
        } else if (msg.find("restore complete") != std::string::npos) {
            SetTweaksStatus(L"Finalizing and rebooting device...", false, 92);
        } else if (msg.find("APPLY SUCCESSFUL") != std::string::npos) {
            SetTweaksStatus(L"Completed successfully. Device is rebooting.", false, 100);
        }
    }

    std::string clean = SanitizeLogLine(msg);
    std::wstring wline = ng::utf8_to_w(clean);
    {
        std::lock_guard<std::mutex> lk(g_logBufMtx);
        if (wline == g_lastLogLine && clean == "[i] Applying configuration to device...") {
            return;
        }
        g_lastLogLine = wline;
        g_logText += wline + L"\r\n";
        ++g_logCount;
        if (g_logText.size() > 64000) {
            g_logText.erase(0, g_logText.size() - 48000);
        }
    }
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_LOG, 0, 0);
}

void CopyToClipboard(const std::wstring& text) {
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* p = GlobalLock(hMem);
        memcpy(p, text.c_str(), bytes);
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
    }
    CloseClipboard();
}

void UpdateTabVisibility() {
    auto show = [](HWND h, bool vis) {
        if (!h) return;
        bool currently = (GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE) != 0;
        if (currently != vis) {
            ShowWindow(h, vis ? SW_SHOW : SW_HIDE);
        }
    };
    if (g_disclaimerVisible || g_alertVisible) {
        show(g_btnCopyUdid, false);
        show(g_btnCopySn, false);
        show(g_btnRefresh, false);
        show(g_comboBundle, false);
        show(g_btnAutoInstall, false);
        show(g_btnCancelPay, false);
        show(g_btnCopyMemo, false);
        show(g_btnApplyTweaks, false);
        show(g_btnRemoveTweaks, false);
        show(g_btnGuide, false);
        show(g_editLog, false);
        show(g_btnCopyLog, false);
        show(g_btnClearLog, false);
        return;
    }
    show(g_btnCopyUdid, false);
    show(g_btnCopySn, true);
    show(g_btnRefresh, true);

    auto snap = autosign::Manager::Instance().Snapshot();
    bool tweaksActive = g_tweaksBusy.load() || (g_tweaksResult != 0);
    bool payMode = snap.has_payment;
    bool isIdle = !payMode && !tweaksActive && (snap.stage == autosign::SignStage::Idle);
    bool isResult = !payMode &&
                    ((snap.stage == autosign::SignStage::Done || snap.stage == autosign::SignStage::Error) ||
                     (!g_tweaksBusy.load() && g_tweaksResult != 0));
    bool isRunning = !payMode && !isIdle && !isResult;

    bool isLicOk = false;
    {
        std::lock_guard<std::mutex> lk(g_devMtx);
        isLicOk = g_devConnected && (g_supportState == SupportState::Supported) && (g_licState == LicenseState::Registered);
    }

    show(g_comboBundle, false);
    show(g_btnAutoInstall, !payMode);
    if (g_btnAutoInstall) EnableWindow(g_btnAutoInstall, (isIdle && isLicOk && !g_tweaksBusy.load()) ? TRUE : FALSE);
    show(g_btnCancelPay, snap.stage == autosign::SignStage::WaitingPayment);
    show(g_btnCopyMemo, payMode);
    if (payMode) {
        MoveWindow(g_btnCopyMemo, 400, 294, 110, 32, TRUE);
        MoveWindow(g_btnCancelPay, 520, 294, 122, 32, TRUE);
    }

    show(g_btnApplyTweaks, !payMode);
    if (g_btnApplyTweaks) EnableWindow(g_btnApplyTweaks, (isIdle && isLicOk && !g_tweaksBusy.load()) ? TRUE : FALSE);
    show(g_btnRemoveTweaks, false);
    show(g_btnGuide, !payMode);
    if (g_btnGuide) EnableWindow(g_btnGuide, TRUE);

    show(g_editLog, false);
    show(g_btnCopyLog, false);
    show(g_btnClearLog, false);
}

void ShowModernAlert(const std::wstring& title, const std::wstring& msg, bool isWarning = true) {
    g_alertTitle = title;
    g_alertMessage = msg;
    g_alertWarning = isWarning;
    g_alertVisible = true;
    UpdateTabVisibility();
    if (g_hwnd) {
        SetFocus(g_hwnd);
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

void DismissModernAlert() {
    if (!g_alertVisible) return;
    g_alertVisible = false;
    UpdateTabVisibility();
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void PollDeviceAsync(bool forceSupportCheck = false) {
    if (forceSupportCheck) g_manualSupportPopup.store(true);
    if (g_pollInFlight.exchange(true)) return;
    std::thread([forceSupportCheck]() {
        ng::Device dev;
        bool ok = dev.open();
        if (!ok && !forceSupportCheck) {
            auto usb = ng::Device::list_devices();
            if (!usb.empty()) {
                std::lock_guard<std::mutex> lk(g_devMtx);
                if (g_devConnected && !g_devInfo.udid.empty()) {
                    for (const auto& u : usb) {
                        if (u.udid == g_devInfo.udid) {
                            g_pollInFlight.store(false);
                            return; // Keep cached UDID/SN while device is physically on USB (e.g. screen off)
                        }
                    }
                }
            }
        }
        bool changed = false;
        bool needSupportCheck = false;
        std::string snToVerify;
        {
            std::lock_guard<std::mutex> lk(g_devMtx);
            if (!ok && (autosign::Manager::Instance().IsBusy() || g_tweaksBusy.load()) && g_devConnected) {
                g_manualSupportPopup.store(false);
                g_pollInFlight.store(false);
                return;
            }
            if (ok && g_devConnected && g_devInfo.udid == dev.udid) {
                if (dev.serial_number.empty()) dev.serial_number = g_devInfo.serial_number;
                if (dev.product_type.empty()) dev.product_type = g_devInfo.product_type;
                if (dev.product_version.empty()) dev.product_version = g_devInfo.product_version;
                if (dev.device_name.empty()) dev.device_name = g_devInfo.device_name;
            }
            bool devPropsChanged = ok && (
                g_devInfo.udid != dev.udid ||
                g_devInfo.serial_number != dev.serial_number ||
                g_devInfo.product_version != dev.product_version ||
                g_devInfo.passcode_enabled != dev.passcode_enabled ||
                g_devInfo.fmip_associated != dev.fmip_associated ||
                g_devInfo.backup_encrypted != dev.backup_encrypted ||
                g_devInfo.activation_state != dev.activation_state);
            if (g_devConnected != ok) {
                changed = true;
            } else if (devPropsChanged) {
                changed = true;
            }
            g_devConnected = ok;
            if (ok) {
                needSupportCheck = forceSupportCheck ||
                                   (g_supportCheckedUdid != dev.udid) ||
                                   (g_supportState == SupportState::Unknown) ||
                                   (g_devInfo.passcode_enabled != dev.passcode_enabled) ||
                                   (g_devInfo.backup_encrypted != dev.backup_encrypted) ||
                                   (g_devInfo.activation_state != dev.activation_state);
                g_devInfo = dev;
                if (needSupportCheck) {
                    g_supportState = SupportState::Checking;
                    g_supportReason.clear();
                    changed = true;
                }
                bool isNewLicCheck = forceSupportCheck || g_licCheckedSn != dev.serial_number || g_licState == LicenseState::Unknown;
                static ULONGLONG g_lastLicPollTick = 0;
                ULONGLONG nowTick = GetTickCount64();
                bool needRealtimeLicRefresh = !dev.serial_number.empty() &&
                                              !autosign::Manager::Instance().IsBusy() &&
                                              !g_tweaksBusy.load() &&
                                              (isNewLicCheck || (nowTick - g_lastLicPollTick >= 3000));
                if (needRealtimeLicRefresh) {
                    g_licCheckedSn = dev.serial_number;
                    g_lastLicPollTick = nowTick;
                    if (isNewLicCheck) {
                        g_licState = LicenseState::Checking;
                        changed = true;
                    }
                    snToVerify = dev.serial_number;
                }
            } else {
                g_devInfo.close();
                if (g_licState != LicenseState::Unknown) {
                    g_licState = LicenseState::Unknown;
                    g_licCheckedSn.clear();
                    changed = true;
                }
                if (g_supportState != SupportState::Unknown || !g_supportCheckedUdid.empty()) {
                    g_supportState = SupportState::Unknown;
                    g_supportReason.clear();
                    g_supportCheckedUdid.clear();
                    g_supportAlertedUdid.clear();
                    changed = true;
                }
            }
        }
        if (changed && g_hwnd) PostMessageW(g_hwnd, WM_APP_DEVICE, 0, 0);

        bool postSupportAlert = false;
        WPARAM supportAlertManual = 0;
        if (ok && needSupportCheck) {
            ng::SupportCheckResult supRes = ng::check_device_support(dev, true);
            std::lock_guard<std::mutex> lk(g_devMtx);
            if (g_devConnected && g_devInfo.udid == dev.udid) {
                g_supportCheckedUdid = dev.udid;
                g_supportState = supRes.supported ? SupportState::Supported : SupportState::NotSupported;
                g_supportReason = supRes.reason;
                bool manualClick = g_manualSupportPopup.exchange(false);
                if (manualClick || g_supportAlertedUdid != dev.udid) {
                    g_supportAlertedUdid = dev.udid;
                    postSupportAlert = true;
                    supportAlertManual = manualClick ? 1 : 0;
                }
            }
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_DEVICE, 0, 0);
        } else if (!ok) {
            if (g_manualSupportPopup.exchange(false)) {
                postSupportAlert = true;
                supportAlertManual = 1;
            }
        }

        if (!snToVerify.empty()) {
            std::string st;
            bool reg = autosign::VerifySerialOnHellochoi(snToVerify, st);
            bool licChanged = false;
            {
                std::lock_guard<std::mutex> lk(g_devMtx);
                if (g_devConnected && g_licCheckedSn == snToVerify) {
                    if (reg) {
                        if (g_licState != LicenseState::Registered) {
                            g_licState = LicenseState::Registered;
                            licChanged = true;
                        }
                    } else if (st == "unregistered" || g_licState == LicenseState::Checking || g_licState == LicenseState::Unknown) {
                        if (g_licState != LicenseState::Unregistered) {
                            g_licState = LicenseState::Unregistered;
                            licChanged = true;
                        }
                    }
                }
            }
            if (licChanged && g_hwnd) PostMessageW(g_hwnd, WM_APP_DEVICE, 0, 0);
        }
        if (postSupportAlert && g_hwnd) {
            PostMessageW(g_hwnd, WM_APP_SUPPORT_ALERT, supportAlertManual, 0);
        }
        g_pollInFlight.store(false);
    }).detach();
}

uint32_t GetSelectedTweakMask() {
    uint32_t mask = 0;
    if (g_tweakStates[0]) mask |= ng::Tweak_DisableOTA;
    if (g_tweakStates[1]) mask |= ng::Tweak_BlockEraseAll;
    if (g_tweakStates[2]) mask |= ng::Tweak_DisableScreenTime;
    if (g_tweakStates[3]) mask |= ng::Tweak_DeleteSTAgent;
    if (g_tweakStates[4]) mask |= ng::Tweak_SkipMDM;
    if (g_tweakStates[5]) mask |= ng::Tweak_HideICloud;
    return mask;
}

void AddRoundRect(Gdiplus::GraphicsPath& path, Gdiplus::RectF r, float rad) {
    float d = rad * 2.f;
    path.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.f, 90.f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.f, 90.f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}

void FillRoundCard(Gdiplus::Graphics& g, float x, float y, float w, float h, float rad,
                   Gdiplus::Color fill, Gdiplus::Color border) {
    Gdiplus::GraphicsPath p;
    AddRoundRect(p, Gdiplus::RectF(x, y, w, h), rad);
    Gdiplus::SolidBrush br(fill);
    Gdiplus::Pen pen(border, 1.f);
    g.FillPath(&br, &p);
    g.DrawPath(&pen, &p);
}

void DrawBrandEmblem(Gdiplus::Graphics& g, float x, float y, float sz) {
    float s = sz / 28.f;
    Gdiplus::GraphicsPath bg;
    AddRoundRect(bg, Gdiplus::RectF(x, y, sz, sz), 7.f * s);
    Gdiplus::LinearGradientBrush bgBr(
        Gdiplus::PointF(x, y), Gdiplus::PointF(x + sz, y + sz),
        Gdiplus::Color(255, 14, 165, 233), Gdiplus::Color(255, 37, 99, 235));
    g.FillPath(&bgBr, &bg);

    // Minimalist white phone glyph inside badge
    Gdiplus::GraphicsPath ph;
    AddRoundRect(ph, Gdiplus::RectF(x + 8.5f * s, y + 5.f * s, 11.f * s, 18.f * s), 2.5f * s);
    Gdiplus::Pen phPen(Gdiplus::Color(255, 248, 250, 252), 1.6f * s);
    g.DrawPath(&phPen, &ph);

    // Emerald check dot at bottom-right
    Gdiplus::SolidBrush emBr(Gdiplus::Color(255, 16, 185, 129));
    g.FillEllipse(&emBr, x + 16.f * s, y + 16.f * s, 9.f * s, 9.f * s);
    Gdiplus::Pen chkPen(Gdiplus::Color(255, 255, 255, 255), 1.4f * s);
    chkPen.SetStartCap(Gdiplus::LineCapRound);
    chkPen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&chkPen, x + 18.5f * s, y + 20.5f * s, x + 20.2f * s, y + 22.2f * s);
    g.DrawLine(&chkPen, x + 20.2f * s, y + 22.2f * s, x + 23.0f * s, y + 18.8f * s);
}

void DrawModuleIcon(Gdiplus::Graphics& g, int idx, float x, float y, float sz, bool enabled) {
    Gdiplus::Color tintBg, tintEdge, accent;
    if (!enabled) {
        tintBg   = Gdiplus::Color(255, 241, 245, 249);
        tintEdge = Gdiplus::Color(255, 226, 232, 240);
        accent   = Gdiplus::Color(255, 148, 163, 184);
    } else {
        switch (idx) {
            case 0: // Disable OTA (Sky Blue)
                tintBg = Gdiplus::Color(255, 224, 242, 254); tintEdge = Gdiplus::Color(255, 186, 230, 253); accent = Gdiplus::Color(255, 2, 132, 199); break;
            case 1: // Block Erase (Rose)
                tintBg = Gdiplus::Color(255, 255, 228, 230); tintEdge = Gdiplus::Color(255, 254, 205, 211); accent = Gdiplus::Color(255, 225, 29, 72); break;
            case 2: // Screen Time (Violet)
                tintBg = Gdiplus::Color(255, 237, 233, 254); tintEdge = Gdiplus::Color(255, 221, 214, 254); accent = Gdiplus::Color(255, 124, 58, 237); break;
            case 3: // Delete Agent (Amber)
                tintBg = Gdiplus::Color(255, 254, 243, 199); tintEdge = Gdiplus::Color(255, 253, 230, 138); accent = Gdiplus::Color(255, 217, 119, 6); break;
            case 4: // Skip MDM (Cyan)
                tintBg = Gdiplus::Color(255, 207, 250, 254); tintEdge = Gdiplus::Color(255, 165, 243, 252); accent = Gdiplus::Color(255, 8, 145, 178); break;
            default: // Hide iCloud (Emerald)
                tintBg = Gdiplus::Color(255, 209, 250, 229); tintEdge = Gdiplus::Color(255, 167, 243, 208); accent = Gdiplus::Color(255, 5, 150, 105); break;
        }
    }
    FillRoundCard(g, x, y, sz, sz, 8.f, tintBg, tintEdge);
    float cx = x + sz * 0.5f;
    float cy = y + sz * 0.5f;
    Gdiplus::Pen p(accent, 1.6f);
    p.SetStartCap(Gdiplus::LineCapRound);
    p.SetEndCap(Gdiplus::LineCapRound);
    p.SetLineJoin(Gdiplus::LineJoinRound);

    switch (idx) {
        case 0: // Disable OTA: Down arrow + slash
            g.DrawLine(&p, cx, cy - 6.f, cx, cy + 4.f);
            g.DrawLine(&p, cx - 3.5f, cy + 1.f, cx, cy + 4.5f);
            g.DrawLine(&p, cx + 3.5f, cy + 1.f, cx, cy + 4.5f);
            g.DrawLine(&p, cx - 6.f, cy + 7.f, cx + 6.f, cy + 7.f);
            g.DrawLine(&p, cx - 6.f, cy - 6.f, cx + 6.f, cy + 5.f);
            break;
        case 1: { // Block Erase: Shield
            Gdiplus::PointF pts[5] = {
                {cx, cy - 7.f}, {cx + 6.f, cy - 4.5f}, {cx + 5.f, cy + 2.5f}, {cx, cy + 7.f}, {cx - 5.f, cy + 2.5f}
            };
            Gdiplus::PointF ptsFull[6] = {
                {cx, cy - 7.f}, {cx + 6.f, cy - 4.5f}, {cx + 5.f, cy + 2.5f}, {cx, cy + 7.f}, {cx - 5.f, cy + 2.5f}, {cx - 6.f, cy - 4.5f}
            };
            g.DrawPolygon(&p, ptsFull, 6);
            g.DrawLine(&p, cx - 2.2f, cy, cx - 0.3f, cy + 2.f);
            g.DrawLine(&p, cx - 0.3f, cy + 2.f, cx + 2.8f, cy - 2.f);
            break;
        }
        case 2: // Screen Time: Clock
            g.DrawEllipse(&p, cx - 6.5f, cy - 6.5f, 13.f, 13.f);
            g.DrawLine(&p, cx, cy - 3.5f, cx, cy);
            g.DrawLine(&p, cx, cy, cx + 3.f, cy + 2.f);
            break;
        case 3: // Delete Agent: CPU / Chip
            g.DrawRectangle(&p, cx - 4.5f, cy - 4.5f, 9.f, 9.f);
            g.DrawLine(&p, cx - 2.f, cy - 7.f, cx - 2.f, cy - 4.5f);
            g.DrawLine(&p, cx + 2.f, cy - 7.f, cx + 2.f, cy - 4.5f);
            g.DrawLine(&p, cx - 2.f, cy + 4.5f, cx - 2.f, cy + 7.f);
            g.DrawLine(&p, cx + 2.f, cy + 4.5f, cx + 2.f, cy + 7.f);
            g.DrawLine(&p, cx - 7.f, cy, cx - 4.5f, cy);
            g.DrawLine(&p, cx + 4.5f, cy, cx + 7.f, cy);
            break;
        case 4: // Skip MDM: Key
            g.DrawEllipse(&p, cx - 6.5f, cy - 3.5f, 6.f, 6.f);
            g.DrawLine(&p, cx - 0.5f, cy - 0.5f, cx + 6.5f, cy - 0.5f);
            g.DrawLine(&p, cx + 3.5f, cy - 0.5f, cx + 3.5f, cy + 2.5f);
            g.DrawLine(&p, cx + 6.0f, cy - 0.5f, cx + 6.0f, cy + 2.f);
            break;
        default: // Hide iCloud: Cloud + stealth slash
            g.DrawArc(&p, cx - 6.5f, cy - 1.5f, 6.f, 6.f, 90.f, 180.f);
            g.DrawArc(&p, cx - 3.5f, cy - 5.5f, 8.f, 8.f, 190.f, 160.f);
            g.DrawArc(&p, cx + 1.5f, cy - 1.5f, 5.5f, 6.f, 270.f, 180.f);
            g.DrawLine(&p, cx - 3.5f, cy + 4.5f, cx + 4.5f, cy + 4.5f);
            g.DrawLine(&p, cx - 6.f, cy - 5.5f, cx + 6.f, cy + 6.f);
            break;
    }
}

void DrawOwnerButton(const DRAWITEMSTRUCT* dis) {
    if (!dis) return;
    Gdiplus::Graphics g(dis->hDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    RECT rc = dis->rcItem;
    Gdiplus::SolidBrush parentBg(Gdiplus::Color(255, 255, 255, 255));
    g.FillRectangle(&parentBg, 0, 0, rc.right, rc.bottom);

    BtnStyle st = BtnStyle::Secondary;
    auto it = g_btnStyles.find(static_cast<int>(dis->CtlID));
    if (it != g_btnStyles.end()) st = it->second;

    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool isPillCopy = (dis->CtlID == ID_BTN_COPY_SN || dis->CtlID == ID_BTN_COPY_UDID || dis->CtlID == ID_BTN_COPY_MEMO);
    bool isSoftDanger = (dis->CtlID == ID_BTN_CANCEL_PAY);
    bool isSmallCheck = (dis->CtlID == ID_BTN_REFRESH);
    bool isPlayBtn = (dis->CtlID == ID_BTN_APPLY_TWEAKS);
    bool isInstallBtn = (dis->CtlID == ID_BTN_AUTO_INSTALL);
    bool isGuideBtn = (dis->CtlID == ID_BTN_GUIDE);

    Gdiplus::Color fill(255, 241, 245, 249), border(255, 203, 213, 225), txtColor(255, 30, 41, 59);
    bool usePrimaryGrad = false;
    if (disabled) {
        fill = Gdiplus::Color(255, 226, 232, 240);
        border = Gdiplus::Color(255, 203, 213, 225);
        txtColor = Gdiplus::Color(255, 148, 163, 184);
    } else if (isPillCopy) {
        fill = pressed ? Gdiplus::Color(255, 219, 234, 254) : Gdiplus::Color(255, 239, 246, 255);
        border = Gdiplus::Color(255, 191, 219, 254);
        txtColor = Gdiplus::Color(255, 29, 78, 216);
    } else if (isSoftDanger) {
        fill = pressed ? Gdiplus::Color(255, 254, 226, 226) : Gdiplus::Color(255, 254, 242, 242);
        border = Gdiplus::Color(255, 254, 202, 202);
        txtColor = Gdiplus::Color(255, 220, 38, 38);
    } else if (isSmallCheck) {
        fill = pressed ? Gdiplus::Color(255, 226, 232, 240) : Gdiplus::Color(255, 248, 250, 252);
        border = Gdiplus::Color(255, 203, 213, 225);
        txtColor = Gdiplus::Color(255, 51, 65, 85);
    } else {
        switch (st) {
            case BtnStyle::Primary:
                usePrimaryGrad = true;
                fill = pressed ? Gdiplus::Color(255, 194, 65, 12) : Gdiplus::Color(255, 234, 88, 12);
                border = Gdiplus::Color(255, 234, 88, 12);
                txtColor = Gdiplus::Color(255, 255, 255, 255);
                break;
            case BtnStyle::Success:
                fill = pressed ? Gdiplus::Color(255, 21, 128, 61) : Gdiplus::Color(255, 22, 163, 74);
                border = Gdiplus::Color(255, 22, 163, 74);
                txtColor = Gdiplus::Color(255, 255, 255, 255);
                break;
            case BtnStyle::Warning:
                fill = pressed ? Gdiplus::Color(255, 180, 83, 9) : Gdiplus::Color(255, 217, 119, 6);
                border = Gdiplus::Color(255, 217, 119, 6);
                txtColor = Gdiplus::Color(255, 255, 255, 255);
                break;
            case BtnStyle::Danger:
                fill = pressed ? Gdiplus::Color(255, 185, 28, 28) : Gdiplus::Color(255, 239, 68, 68);
                border = Gdiplus::Color(255, 239, 68, 68);
                txtColor = Gdiplus::Color(255, 255, 255, 255);
                break;
            default:
                fill = pressed ? Gdiplus::Color(255, 226, 232, 240) : Gdiplus::Color(255, 248, 250, 252);
                border = Gdiplus::Color(255, 203, 213, 225);
                txtColor = Gdiplus::Color(255, 51, 65, 85);
                break;
        }
    }

    float rad = (isPillCopy || isSmallCheck) ? 6.f : 9.f;
    if (usePrimaryGrad && !disabled) {
        Gdiplus::GraphicsPath p;
        AddRoundRect(p, Gdiplus::RectF(0.5f, 0.5f, static_cast<float>(rc.right - 2), static_cast<float>(rc.bottom - 2)), rad);
        Gdiplus::LinearGradientBrush grad(
            Gdiplus::PointF(0.f, 0.f), Gdiplus::PointF(static_cast<float>(rc.right), static_cast<float>(rc.bottom)),
            pressed ? Gdiplus::Color(255, 194, 65, 12) : Gdiplus::Color(255, 249, 115, 22),
            pressed ? Gdiplus::Color(255, 154, 52, 18) : Gdiplus::Color(255, 220, 38, 38));
        Gdiplus::Pen pen(Gdiplus::Color(255, 234, 88, 12), 1.f);
        g.FillPath(&grad, &p);
        g.DrawPath(&pen, &p);
    } else {
        FillRoundCard(g, 0.5f, 0.5f, static_cast<float>(rc.right - 2), static_cast<float>(rc.bottom - 2), rad, fill, border);
    }

    if (dis->CtlID == ID_BTN_COPY_SN || dis->CtlID == ID_BTN_COPY_UDID) {
        float cx = static_cast<float>(rc.right) * 0.5f;
        float cy = static_cast<float>(rc.bottom) * 0.5f;
        Gdiplus::Pen icPen(txtColor, 1.4f);
        g.DrawRectangle(&icPen, cx - 2.5f, cy - 5.5f, 7.5f, 8.5f);
        Gdiplus::SolidBrush frontFill(fill);
        g.FillRectangle(&frontFill, cx - 5.5f, cy - 2.5f, 7.5f, 8.5f);
        g.DrawRectangle(&icPen, cx - 5.5f, cy - 2.5f, 7.5f, 8.5f);
        return;
    }

    wchar_t txt[128]{};
    GetWindowTextW(dis->hwndItem, txt, 128);
    Gdiplus::FontFamily ff(L"Segoe UI");
    float fSize = (isPillCopy || isSmallCheck) ? 11.f : 13.f;
    Gdiplus::Font font(&ff, fSize, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush textBr(txtColor);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    if (isPlayBtn || isInstallBtn || isGuideBtn) {
        Gdiplus::RectF textBounds;
        g.MeasureString(txt, -1, &font, Gdiplus::PointF(0.f, 0.f), &textBounds);
        const float iconW = isGuideBtn ? 13.f : 11.f;
        const float gap = 6.f;
        const float totalW = iconW + gap + textBounds.Width;
        const float startX = (static_cast<float>(rc.right) - totalW) * 0.5f;
        const float cy = static_cast<float>(rc.bottom) * 0.5f;

        if (isPlayBtn) {
            Gdiplus::PointF tri[3] = {
                {startX + 1.f, cy - 5.f},
                {startX + 9.f, cy},
                {startX + 1.f, cy + 5.f}
            };
            g.FillPolygon(&textBr, tri, 3);
        } else if (isGuideBtn) {
            // Play-circle video icon
            Gdiplus::Pen vcPen(Gdiplus::Color(255, 234, 88, 12), 1.5f);
            g.DrawEllipse(&vcPen, startX, cy - 6.5f, 13.f, 13.f);
            Gdiplus::SolidBrush vcTri(Gdiplus::Color(255, 234, 88, 12));
            Gdiplus::PointF tri[3] = {
                {startX + 5.f, cy - 3.5f},
                {startX + 9.8f, cy},
                {startX + 5.f, cy + 3.5f}
            };
            g.FillPolygon(&vcTri, tri, 3);
        } else {
            // App install box + down arrow icon
            Gdiplus::Pen icPen(txtColor, 1.5f);
            g.DrawRectangle(&icPen, startX + 1.f, cy - 5.5f, 9.f, 11.f);
            g.DrawLine(&icPen, startX + 5.5f, cy - 2.5f, startX + 5.5f, cy + 2.5f);
            g.DrawLine(&icPen, startX + 3.2f, cy + 0.3f, startX + 5.5f, cy + 2.6f);
            g.DrawLine(&icPen, startX + 7.8f, cy + 0.3f, startX + 5.5f, cy + 2.6f);
        }

        Gdiplus::StringFormat leftFmt;
        leftFmt.SetAlignment(Gdiplus::StringAlignmentNear);
        leftFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(txt, -1, &font,
                     Gdiplus::RectF(startX + iconW + gap, 0.f, textBounds.Width + 6.f, static_cast<float>(rc.bottom)),
                     &leftFmt, &textBr);
        return;
    }

    g.DrawString(txt, -1, &font, Gdiplus::RectF(0.f, 0.f, static_cast<float>(rc.right), static_cast<float>(rc.bottom)), &fmt, &textBr);
}

void PaintWindow(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);

    // Off-screen double buffering to eliminate any flicker
    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    {
        Gdiplus::Graphics g(memDc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        // Clean Light Cool-Slate Canvas (original palette with upgraded layout & icons)
        Gdiplus::SolidBrush canvasBg(Gdiplus::Color(255, 238, 242, 246));
        Gdiplus::SolidBrush headerBg(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::Pen dividerPen(Gdiplus::Color(255, 226, 232, 240), 1.f);

        g.FillRectangle(&canvasBg, 0, 0, rc.right, rc.bottom);
        g.FillRectangle(&headerBg, 0, 0, rc.right, 48);
        g.DrawLine(&dividerPen, 0, 48, rc.right, 48);

        Gdiplus::Color cardBg(255, 255, 255, 255);
        Gdiplus::Color cardBorder(255, 226, 232, 240);
        Gdiplus::Color subCardBg(255, 248, 250, 252);
        Gdiplus::Color subCardBorder(255, 226, 232, 240);
        Gdiplus::Color trackBg(255, 241, 245, 249);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::FontFamily monoFf(L"Consolas");
        Gdiplus::Font brandFont(&ff, 15.f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font titleFont(&ff, 15.f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font subFont(&ff, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font boldSubFont(&ff, 12.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font labelFont(&ff, 10.f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font badgeFont(&ff, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font monoFont(&monoFf, 11.f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush ink(Gdiplus::Color(255, 15, 23, 42));
        Gdiplus::SolidBrush muted(Gdiplus::Color(255, 100, 116, 139));
        Gdiplus::SolidBrush lightMuted(Gdiplus::Color(255, 148, 163, 184));
        Gdiplus::SolidBrush blue(Gdiplus::Color(255, 10, 132, 255));
        Gdiplus::SolidBrush green(Gdiplus::Color(255, 21, 128, 61));
        Gdiplus::SolidBrush greenDot(Gdiplus::Color(255, 34, 197, 94));
        Gdiplus::SolidBrush amber(Gdiplus::Color(255, 180, 83, 9));
        Gdiplus::SolidBrush red(Gdiplus::Color(255, 220, 38, 38));
        Gdiplus::SolidBrush whiteTxt(Gdiplus::Color(255, 255, 255, 255));

        Gdiplus::StringFormat cf;
        cf.SetAlignment(Gdiplus::StringAlignmentCenter);
        cf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::StringFormat vcf;
        vcf.SetAlignment(Gdiplus::StringAlignmentNear);
        vcf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        // Gather device info
        bool connected = false;
        bool idLock = false;
        bool passcodeOn = false;
        LicenseState licState = LicenseState::Unknown;
        SupportState supState = SupportState::Unknown;
        std::wstring devModel = L"iPhone";
        std::wstring devSub = L"Waiting for USB...";
        std::wstring udidStr = L"Not connected";
        std::wstring snStr = L"Not connected";
        {
            std::lock_guard<std::mutex> lk(g_devMtx);
            connected = g_devConnected;
            licState = g_licState;
            supState = g_supportState;
            if (connected) {
                idLock = g_devInfo.passcode_enabled;
                passcodeOn = g_devInfo.passcode_enabled;
                devModel = (g_devInfo.product_type.find("iPad") != std::string::npos) ? L"iPad" : L"iPhone";
                devSub = ng::utf8_to_w(g_devInfo.product_type + " \xE2\x80\xA2 iOS " + g_devInfo.product_version);
                udidStr = ng::utf8_to_w(g_devInfo.udid);
                snStr = ng::utf8_to_w(g_devInfo.serial_number);
            }
        }
        bool licOk = connected && (supState == SupportState::Supported) && (licState == LicenseState::Registered);

        // Top Brand Header Bar (y=0..48)
        {
            HICON hLogo = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 28, 28, LR_DEFAULTCOLOR));
            if (hLogo) {
                Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromHICON(hLogo);
                if (bmp) {
                    g.DrawImage(bmp, 16.f, 10.f, 28.f, 28.f);
                    delete bmp;
                } else {
                    DrawBrandEmblem(g, 16.f, 10.f, 28.f);
                }
                DestroyIcon(hLogo);
            } else {
                DrawBrandEmblem(g, 16.f, 10.f, 28.f);
            }
        }
        g.DrawString(L"V-Tool Hidden USB Tool", -1, &brandFont, Gdiplus::PointF(52.f, 14.f), &ink);
        FillRoundCard(g, 246.f, 15.f, 34.f, 18.f, 9.f,
                      Gdiplus::Color(255, 255, 247, 237), Gdiplus::Color(255, 254, 215, 170));
        g.DrawString(L"Pro", -1, &labelFont, Gdiplus::RectF(246.f, 15.f, 34.f, 18.f), &cf, &amber);
        FillRoundCard(g, 286.f, 15.f, 38.f, 18.f, 9.f, subCardBg, Gdiplus::Color(255, 203, 213, 225));
        g.DrawString(L"V3.0", -1, &labelFont, Gdiplus::RectF(286.f, 15.f, 38.f, 18.f), &cf, &ink);
        FillRoundCard(g, 330.f, 15.f, 178.f, 18.f, 9.f,
                      Gdiplus::Color(255, 236, 253, 245), Gdiplus::Color(255, 167, 243, 208));
        g.DrawString(L"Supports up to iOS 27.3 RC", -1, &labelFont, Gdiplus::RectF(330.f, 15.f, 178.f, 18.f), &cf, &green);

        // Header Right: USB Connection Pill
        FillRoundCard(g, 524.f, 12.f, 200.f, 24.f, 12.f, subCardBg, cardBorder);
        g.FillEllipse(connected ? &greenDot : &lightMuted, 534, 21, 6, 6);
        g.DrawString(devSub.c_str(), -1, &labelFont, Gdiplus::RectF(546.f, 12.f, 172.f, 24.f), &vcf, connected ? &ink : &muted);

        // Left Sidebar Card (x=16, y=56, w=276, h=286) with reinforced shadow & border
        FillRoundCard(g, 17.f, 58.f, 276.f, 286.f, 12.f, Gdiplus::Color(18, 15, 23, 42), Gdiplus::Color(0, 0, 0, 0));
        FillRoundCard(g, 16.f, 56.f, 276.f, 286.f, 12.f, cardBg, Gdiplus::Color(255, 203, 213, 225));

        // Sidebar Header: Smartphone icon + Device Name + Connected status
        FillRoundCard(g, 26.f, 64.f, 22.f, 24.f, 5.f,
                      connected ? Gdiplus::Color(255, 239, 246, 255) : subCardBg,
                      connected ? Gdiplus::Color(255, 191, 219, 254) : subCardBorder);
        Gdiplus::Pen phonePen(connected ? Gdiplus::Color(255, 10, 132, 255) : Gdiplus::Color(255, 148, 163, 184), 1.4f);
        g.DrawRectangle(&phonePen, 32.f, 68.f, 10.f, 16.f);
        Gdiplus::SolidBrush notchBr(connected ? Gdiplus::Color(255, 10, 132, 255) : Gdiplus::Color(255, 148, 163, 184));
        g.FillRectangle(&notchBr, 35.f, 70.f, 4.f, 1.5f);
        std::wstring devTitle = connected ? devModel : L"No Device";
        g.DrawString(devTitle.c_str(), -1, &boldSubFont, Gdiplus::RectF(56.f, 65.f, 76.f, 22.f), &vcf, connected ? &ink : &muted);
        Gdiplus::StringFormat rAlign;
        rAlign.SetAlignment(Gdiplus::StringAlignmentFar);
        rAlign.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(connected ? L"\x25CF Connected" : L"\x25CB Waiting", -1, &labelFont,
                     Gdiplus::RectF(172.f, 65.f, 110.f, 22.f), &rAlign, connected ? &green : &red);

        Gdiplus::Pen infoRowPen(Gdiplus::Color(255, 241, 245, 249), 1.f);
        g.DrawLine(&infoRowPen, 26, 94, 282, 94);

        Gdiplus::Pen rowIcPen(Gdiplus::Color(255, 100, 116, 139), 1.25f);

        // Row 1: UDID
        g.DrawRectangle(&rowIcPen, 28.f, 107.f, 11.f, 9.f);
        g.DrawLine(&rowIcPen, 31.f, 110.f, 36.f, 110.f);
        g.DrawLine(&rowIcPen, 31.f, 113.f, 35.f, 113.f);
        g.DrawString(L"UDID", -1, &labelFont, Gdiplus::RectF(44.f, 101.f, 44.f, 22.f), &vcf, &muted);
        Gdiplus::StringFormat udidFmt;
        udidFmt.SetAlignment(Gdiplus::StringAlignmentNear);
        udidFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        udidFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        udidFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(udidStr.c_str(), -1, &monoFont, Gdiplus::RectF(88.f, 101.f, 194.f, 22.f), &udidFmt, connected ? &ink : &lightMuted);
        g.DrawLine(&infoRowPen, 26, 128, 282, 128);

        // Row 2: Serial + Copy button
        g.DrawLine(&rowIcPen, 28.f, 140.f, 28.f, 148.f);
        g.DrawLine(&rowIcPen, 31.f, 140.f, 31.f, 148.f);
        g.DrawLine(&rowIcPen, 35.f, 140.f, 35.f, 148.f);
        g.DrawLine(&rowIcPen, 38.f, 140.f, 38.f, 148.f);
        g.DrawString(L"Serial", -1, &labelFont, Gdiplus::RectF(44.f, 133.f, 44.f, 22.f), &vcf, &muted);
        g.DrawString(snStr.c_str(), -1, &monoFont, Gdiplus::RectF(88.f, 133.f, 162.f, 22.f), &vcf, connected ? &ink : &lightMuted);
        g.DrawLine(&infoRowPen, 26, 160, 282, 160);

        // Row 3: License + Check button
        g.DrawEllipse(&rowIcPen, 28.f, 173.f, 5.f, 5.f);
        g.DrawLine(&rowIcPen, 33.f, 175.5f, 39.f, 175.5f);
        g.DrawLine(&rowIcPen, 37.f, 175.5f, 37.f, 178.f);
        g.DrawString(L"License", -1, &labelFont, Gdiplus::RectF(44.f, 166.f, 44.f, 22.f), &vcf, &muted);
        if (!connected) {
            FillRoundCard(g, 88.f, 167.f, 44.f, 20.f, 10.f, trackBg, cardBorder);
            g.DrawString(L"N/A", -1, &labelFont, Gdiplus::RectF(88.f, 167.f, 44.f, 20.f), &cf, &lightMuted);
        } else {
            const wchar_t* licTag = (licState == LicenseState::Registered) ? L"Registered"
                                  : (licState == LicenseState::Checking ? L"Checking..." : L"Unregistered");
            Gdiplus::Color lBg = (licState == LicenseState::Registered) ? Gdiplus::Color(255, 220, 252, 231)
                               : (licState == LicenseState::Checking ? Gdiplus::Color(255, 239, 246, 255) : Gdiplus::Color(255, 254, 226, 226));
            Gdiplus::Color lEd = (licState == LicenseState::Registered) ? Gdiplus::Color(255, 187, 247, 208)
                               : (licState == LicenseState::Checking ? Gdiplus::Color(255, 191, 219, 254) : Gdiplus::Color(255, 254, 202, 202));
            Gdiplus::SolidBrush* licBr = (licState == LicenseState::Registered) ? &green
                                       : (licState == LicenseState::Checking ? &blue : &red);
            FillRoundCard(g, 88.f, 167.f, 92.f, 20.f, 10.f, lBg, lEd);
            g.DrawString(licTag, -1, &labelFont, Gdiplus::RectF(88.f, 167.f, 92.f, 20.f), &cf, licBr);
        }
        g.DrawLine(&infoRowPen, 26, 193, 282, 193);

        // Row 4: ID Lock
        g.DrawRectangle(&rowIcPen, 29.f, 206.f, 8.f, 6.f);
        g.DrawArc(&rowIcPen, 30.5f, 202.f, 5.f, 6.f, 180.f, 180.f);
        g.DrawString(L"ID Lock", -1, &labelFont, Gdiplus::RectF(44.f, 199.f, 44.f, 22.f), &vcf, &muted);
        if (!connected) {
            FillRoundCard(g, 88.f, 200.f, 44.f, 20.f, 10.f, trackBg, cardBorder);
            g.DrawString(L"N/A", -1, &labelFont, Gdiplus::RectF(88.f, 200.f, 44.f, 20.f), &cf, &lightMuted);
        } else if (supState == SupportState::Checking || supState == SupportState::Unknown) {
            FillRoundCard(g, 88.f, 200.f, 92.f, 20.f, 10.f,
                          Gdiplus::Color(255, 239, 246, 255), Gdiplus::Color(255, 191, 219, 254));
            g.DrawString(L"Checking...", -1, &labelFont, Gdiplus::RectF(88.f, 200.f, 92.f, 20.f), &cf, &blue);
        } else if (supState == SupportState::NotSupported) {
            FillRoundCard(g, 88.f, 200.f, 112.f, 20.f, 10.f,
                          Gdiplus::Color(255, 254, 226, 226), Gdiplus::Color(255, 254, 202, 202));
            g.FillEllipse(&red, 96, 207, 5, 5);
            g.DrawString(idLock ? L"ON \x2022 Blocked" : L"Not Supported", -1, &labelFont, Gdiplus::RectF(106.f, 200.f, 90.f, 20.f), &vcf, &red);
        } else {
            FillRoundCard(g, 88.f, 200.f, 112.f, 20.f, 10.f,
                          Gdiplus::Color(255, 220, 252, 231), Gdiplus::Color(255, 187, 247, 208));
            g.FillEllipse(&greenDot, 96, 207, 5, 5);
            g.DrawString(L"OFF \x2022 Ready", -1, &labelFont, Gdiplus::RectF(106.f, 200.f, 90.f, 20.f), &vcf, &green);
        }

        auto snap = autosign::Manager::Instance().Snapshot();
        int stIdx = static_cast<int>(snap.stage);
        bool tweaksActive = g_tweaksBusy.load() || (g_tweaksResult != 0);
        std::wstring twSt;
        bool twErr = false;
        int twProg = 0;
        {
            std::lock_guard<std::mutex> lk(g_tweaksMtx);
            twSt = g_tweaksStatus;
            twErr = g_tweaksError;
            twProg = g_tweaksProgress;
        }
        bool showMenu = !snap.has_payment && !tweaksActive && (snap.stage == autosign::SignStage::Idle);
        bool isRunningFlow = (!snap.has_payment && (snap.stage != autosign::SignStage::Idle && snap.stage != autosign::SignStage::Error && snap.stage != autosign::SignStage::Done)) || g_tweaksBusy.load();

        // Right Workspace Top: Modules 3x2 Card (x=304, y=56, w=420, h=166) - ALWAYS VISIBLE
        FillRoundCard(g, 305.f, 58.f, 420.f, 166.f, 12.f, Gdiplus::Color(18, 15, 23, 42), Gdiplus::Color(0, 0, 0, 0));
        FillRoundCard(g, 304.f, 56.f, 420.f, 166.f, 12.f, cardBg, Gdiplus::Color(255, 203, 213, 225));
        int activeCnt = 0;
        for (bool s : g_tweakStates) {
            if (s) ++activeCnt;
        }
        bool anyOn = (activeCnt > 0);
        std::wstring modHeader = L"Data (" + std::to_wstring(activeCnt) + L" selected)";
        g.DrawString(modHeader.c_str(), -1, &boldSubFont, Gdiplus::RectF(316.f, 62.f, 200.f, 22.f), &vcf, &ink);
        FillRoundCard(g, 636.f, 62.f, 76.f, 22.f, 7.f, subCardBg, Gdiplus::Color(255, 203, 213, 225));
        g.DrawString(anyOn ? L"Clear All" : L"Select All", -1, &labelFont,
                     Gdiplus::RectF(636.f, 62.f, 76.f, 22.f), &cf, (licOk && !isRunningFlow) ? &ink : &lightMuted);
        g.DrawLine(&dividerPen, 314, 90, 714, 90);

        const wchar_t* twTitle[] = {
            L"Disable OTA",
            L"Block Erase",
            L"Screen Time",
            L"Delete Agent",
            L"Skip MDM",
            L"Hide iCloud"
        };
        for (int i = 0; i < 6; ++i) {
            int col = i % 3;
            int row = i / 3;
            float rx = 314.f + col * 135.f;
            float ry = 98.f + row * 56.f;
            bool on = g_tweakStates[i];
            bool rowActive = on && licOk;
            FillRoundCard(g, rx, ry, 130.f, 48.f, 8.f,
                          rowActive ? Gdiplus::Color(255, 255, 247, 237) : Gdiplus::Color(255, 248, 250, 252),
                          rowActive ? Gdiplus::Color(255, 253, 186, 116) : Gdiplus::Color(255, 226, 232, 240));

            g.DrawString(twTitle[i], -1, &labelFont, Gdiplus::RectF(rx + 8.f, ry, 84.f, 48.f), &vcf, licOk ? &ink : &lightMuted);

            float sx = rx + 94.f;
            float sy = ry + 15.f;
            Gdiplus::Color swFill = !licOk ? Gdiplus::Color(255, 226, 232, 240)
                                           : (on ? Gdiplus::Color(255, 16, 185, 129) : Gdiplus::Color(255, 203, 213, 225));
            FillRoundCard(g, sx, sy, 28.f, 18.f, 9.f, swFill, swFill);
            float kx = on ? (sx + 12.f) : (sx + 2.f);
            Gdiplus::SolidBrush knobShadow(Gdiplus::Color(35, 15, 23, 42));
            g.FillEllipse(&knobShadow, kx, sy + 2.5f, 14.f, 14.f);
            g.FillEllipse(&whiteTxt, kx, sy + 2.f, 14.f, 14.f);
        }

        // Right Workspace Bottom: Inline Progress & Status Card (x=304, y=232, w=420, h=110) - ALWAYS VISIBLE
        FillRoundCard(g, 305.f, 234.f, 420.f, 110.f, 12.f, Gdiplus::Color(18, 15, 23, 42), Gdiplus::Color(0, 0, 0, 0));
        FillRoundCard(g, 304.f, 232.f, 420.f, 110.f, 12.f, cardBg, Gdiplus::Color(255, 203, 213, 225));

        int activePct = tweaksActive ? (g_tweaksResult == 1 ? 100 : twProg) : snap.progress;
        if (activePct < 0) activePct = 0;
        if (activePct > 100) activePct = 100;

        bool isWorking = tweaksActive
            ? g_tweaksBusy.load()
            : (!snap.has_payment && (snap.stage != autosign::SignStage::Idle && snap.stage != autosign::SignStage::Error && snap.stage != autosign::SignStage::Done));
        bool isResult = tweaksActive ? !g_tweaksBusy.load() : (!snap.has_payment && (snap.stage == autosign::SignStage::Error || snap.stage == autosign::SignStage::Done));

        const wchar_t* stepLabelsInstall[] = {L"Device", L"License", L"Sign", L"Install"};
        const wchar_t* stepLabelsProcess[] = {L"USB", L"Backup", L"Data", L"Reboot"};
        const wchar_t* stepLabelsRestore[] = {L"USB", L"Backup", L"Restore", L"Reboot"};
        const wchar_t** stepLabels = tweaksActive
            ? (g_tweaksMode == 2 ? stepLabelsRestore : stepLabelsProcess)
            : (snap.stage != autosign::SignStage::Idle ? stepLabelsInstall : stepLabelsProcess);

        float stepXs[] = {328.f, 428.f, 528.f, 628.f};
        float cy = 252.f;
        for (int i = 0; i < 3; ++i) {
            bool lineDone = false;
            if (isResult && !(tweaksActive ? (g_tweaksResult == 2) : (snap.stage == autosign::SignStage::Error))) {
                lineDone = true;
            } else if (isWorking) {
                lineDone = tweaksActive
                    ? ((i == 0 && activePct >= 25) || (i == 1 && activePct >= 55) || (i == 2 && activePct >= 90))
                    : ((i == 0 && connected) || (i == 1 && stIdx > 1) || (i == 2 && stIdx > 5));
            }
            Gdiplus::Pen lp(lineDone ? Gdiplus::Color(255, 16, 185, 129) : Gdiplus::Color(255, 203, 213, 225), 1.5f);
            g.DrawLine(&lp, stepXs[i] + 58.f, cy, stepXs[i + 1] - 13.f, cy);
        }
        for (int i = 0; i < 4; ++i) {
            bool done = false;
            bool active = false;
            if (isResult && !(tweaksActive ? (g_tweaksResult == 2) : (snap.stage == autosign::SignStage::Error))) {
                done = true;
            } else if (isWorking) {
                if (tweaksActive) {
                    done = (i == 0 && activePct >= 25) || (i == 1 && activePct >= 55) || (i == 2 && activePct >= 90);
                    active = !done && ((i == 0 && activePct < 25) || (i == 1 && activePct >= 25 && activePct < 55) ||
                                       (i == 2 && activePct >= 55 && activePct < 90) || (i == 3 && activePct >= 90));
                } else {
                    done = (i == 0 && connected) || (i == 1 && stIdx > 1) || (i == 2 && stIdx > 5) || (i == 3 && stIdx == 8);
                    active = (i == 1 && stIdx == 1) || (i == 2 && stIdx >= 2 && stIdx <= 5) || (i == 3 && stIdx >= 6 && stIdx <= 7);
                }
            }
            Gdiplus::RectF cr(stepXs[i] - 9.f, cy - 9.f, 18.f, 18.f);
            Gdiplus::SolidBrush cFill(done ? Gdiplus::Color(255, 16, 185, 129)
                                           : (active ? Gdiplus::Color(255, 249, 115, 22) : Gdiplus::Color(255, 226, 232, 240)));
            g.FillEllipse(&cFill, cr);
            std::wstring num = done ? L"\x2713" : std::to_wstring(i + 1);
            g.DrawString(num.c_str(), -1, &labelFont, cr, &cf, (done || active) ? &whiteTxt : &muted);
            g.DrawString(stepLabels[i], -1, &labelFont, Gdiplus::RectF(stepXs[i] + 12.f, cy - 8.f, 44.f, 16.f), &vcf,
                         done ? &green : (active ? &amber : &muted));
        }

        // Inline Progress Bar (x=318, y=276, w=392, h=8)
        bool isErrResult = isResult && (tweaksActive ? (g_tweaksResult == 2) : (snap.stage == autosign::SignStage::Error));
        int barPct = isWorking ? activePct : (isResult && !isErrResult ? 100 : 0);
        FillRoundCard(g, 318.f, 276.f, 392.f, 8.f, 4.f, trackBg, trackBg);
        if (barPct > 0) {
            float fw = 392.f * (static_cast<float>(barPct) / 100.f);
            if (fw < 8.f) fw = 8.f;
            Gdiplus::Color barCol = isErrResult ? Gdiplus::Color(255, 239, 68, 68)
                                                : (barPct >= 100 ? Gdiplus::Color(255, 16, 185, 129) : Gdiplus::Color(255, 249, 115, 22));
            FillRoundCard(g, 318.f, 276.f, fw, 8.f, 4.f, barCol, barCol);
        }

        // Inline Status Text + Percentage
        std::wstring statusLine;
        Gdiplus::SolidBrush* stBr = &muted;
        if (isWorking) {
            statusLine = tweaksActive ? twSt : (snap.subtitle.empty() ? L"Processing..." : snap.subtitle);
            stBr = &ink;
        } else if (isResult) {
            statusLine = tweaksActive ? twSt : (snap.error_detail.empty() ? snap.subtitle : snap.error_detail);
            stBr = isErrResult ? &red : &green;
        } else if (!connected) {
            statusLine = L"Connect device via USB.";
        } else if (supState == SupportState::Checking || supState == SupportState::Unknown) {
            statusLine = L"Checking device...";
            stBr = &blue;
        } else if (supState == SupportState::NotSupported) {
            statusLine = L"Device not supported.";
            stBr = &red;
        } else if (licState == LicenseState::Checking) {
            statusLine = L"Verifying Serial...";
            stBr = &blue;
        } else if (licState != LicenseState::Registered) {
            statusLine = L"Register Serial to continue.";
            stBr = &amber;
        } else {
            statusLine = twSt.empty() ? L"Ready." : twSt;
            stBr = twErr ? &amber : &green;
        }
        Gdiplus::StringFormat stFmt;
        stFmt.SetAlignment(Gdiplus::StringAlignmentNear);
        stFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        stFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        stFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(statusLine.c_str(), -1, &boldSubFont, Gdiplus::RectF(318.f, 298.f, 336.f, 24.f), &stFmt, stBr);
        std::wstring pctStr = std::to_wstring(barPct) + L"%";
        Gdiplus::StringFormat rf;
        rf.SetAlignment(Gdiplus::StringAlignmentFar);
        rf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(pctStr.c_str(), -1, &boldSubFont, Gdiplus::RectF(656.f, 298.f, 54.f, 24.f), &rf, isErrResult ? &red : (barPct >= 100 ? &green : &ink));

        // Full-Cover Startup Disclaimer & Animated BrandLogo
        if (g_disclaimerVisible) {
            Gdiplus::SolidBrush fullCover(Gdiplus::Color(255, 238, 242, 246));
            g.FillRectangle(&fullCover, 0, 0, rc.right, rc.bottom);

            float dx = 16.f, dy = 16.f, dw = 708.f, dh = 324.f;
            FillRoundCard(g, dx + 2.f, dy + 6.f, dw, dh, 14.f,
                          Gdiplus::Color(40, 15, 23, 42), Gdiplus::Color(0, 0, 0, 0));
            FillRoundCard(g, dx, dy, dw, dh, 14.f, cardBg, cardBorder);

            // Left Animated Brand Panel (x=30, y=30, w=224, h=296)
            FillRoundCard(g, 30.f, 30.f, 224.f, 296.f, 12.f,
                          Gdiplus::Color(255, 255, 247, 237), Gdiplus::Color(255, 254, 215, 170));

            float lcx = 142.f, lcy = 126.f;
            float pulse = 0.5f + 0.5f * std::sinf(g_animPhase);
            float r1 = 36.f + 8.f * pulse;
            float r2 = 46.f + 10.f * (1.f - pulse);
            int a1 = static_cast<int>(90.f * (1.f - pulse) + 25.f);
            int a2 = static_cast<int>(60.f * pulse + 15.f);
            Gdiplus::Pen halo1(Gdiplus::Color(a1, 249, 115, 22), 2.f);
            Gdiplus::Pen halo2(Gdiplus::Color(a2, 234, 88, 12), 1.5f);
            g.DrawEllipse(&halo1, lcx - r1, lcy - r1, r1 * 2.f, r1 * 2.f);
            g.DrawEllipse(&halo2, lcx - r2, lcy - r2, r2 * 2.f, r2 * 2.f);

            Gdiplus::Pen spinPen(Gdiplus::Color(220, 234, 88, 12), 2.8f);
            spinPen.SetStartCap(Gdiplus::LineCapRound);
            spinPen.SetEndCap(Gdiplus::LineCapRound);
            float spinAng = std::fmodf(g_animPhase * 55.f, 360.f);
            g.DrawArc(&spinPen, lcx - 32.f, lcy - 32.f, 64.f, 64.f, spinAng, 110.f);
            g.DrawArc(&spinPen, lcx - 32.f, lcy - 32.f, 64.f, 64.f, spinAng + 180.f, 70.f);

            {
                HICON hBigLogo = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
                if (hBigLogo) {
                    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromHICON(hBigLogo);
                    if (bmp) {
                        g.DrawImage(bmp, lcx - 24.f, lcy - 24.f, 48.f, 48.f);
                        delete bmp;
                    } else {
                        DrawBrandEmblem(g, lcx - 24.f, lcy - 24.f, 48.f);
                    }
                    DestroyIcon(hBigLogo);
                } else {
                    DrawBrandEmblem(g, lcx - 24.f, lcy - 24.f, 48.f);
                }
            }

            g.DrawString(L"V-Tool Hidden USB Tool", -1, &boldSubFont,
                         Gdiplus::RectF(36.f, 196.f, 212.f, 22.f), &cf, &ink);
            FillRoundCard(g, 100.f, 224.f, 38.f, 18.f, 9.f,
                          Gdiplus::Color(255, 255, 237, 213), Gdiplus::Color(255, 253, 186, 116));
            g.DrawString(L"Pro", -1, &labelFont, Gdiplus::RectF(100.f, 224.f, 38.f, 18.f), &cf, &amber);
            FillRoundCard(g, 144.f, 224.f, 40.f, 18.f, 9.f, cardBg, Gdiplus::Color(255, 203, 213, 225));
            g.DrawString(L"V3.0", -1, &labelFont, Gdiplus::RectF(144.f, 224.f, 40.f, 18.f), &cf, &ink);
            g.DrawString(L"Supports up to iOS 27.3 RC", -1, &labelFont,
                         Gdiplus::RectF(36.f, 252.f, 212.f, 18.f), &cf, &green);

            // Right Terms & Disclaimer Panel (x=270, y=30, w=440, h=296)
            g.DrawString(L"Disclaimer & Terms of Use", -1, &titleFont,
                         Gdiplus::RectF(270.f, 36.f, 440.f, 26.f), &vcf, &ink);
            Gdiplus::Pen divPen(Gdiplus::Color(255, 226, 232, 240), 1.f);
            g.DrawLine(&divPen, 270.f, 70.f, 710.f, 70.f);

            FillRoundCard(g, 270.f, 82.f, 440.f, 174.f, 10.f,
                          Gdiplus::Color(255, 248, 250, 252), Gdiplus::Color(255, 203, 213, 225));
            Gdiplus::StringFormat bodyFmt;
            bodyFmt.SetAlignment(Gdiplus::StringAlignmentNear);
            bodyFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            const wchar_t* bodyTxt =
                L"This software is strictly for authorized device owners and\n"
                L"service technicians for legitimate maintenance only.\n\n"
                L"\x2022  You confirm you own the device or have owner permission.\n"
                L"\x2022  Always back up important data before proceeding.\n"
                L"\x2022  You assume full responsibility for all actions performed.\n"
                L"\x2022  The developer is not liable for misuse or data loss.";
            g.DrawString(bodyTxt, -1, &subFont,
                         Gdiplus::RectF(286.f, 90.f, 406.f, 158.f), &bodyFmt, &ink);

            float by = 276.f, bh = 38.f;
            FillRoundCard(g, 270.f, by, 148.f, bh, 9.f,
                          Gdiplus::Color(255, 241, 245, 249), Gdiplus::Color(255, 203, 213, 225));
            g.DrawString(L"Exit", -1, &boldSubFont, Gdiplus::RectF(270.f, by, 148.f, bh), &cf, &ink);

            Gdiplus::GraphicsPath okPath;
            AddRoundRect(okPath, Gdiplus::RectF(430.f, by, 278.f, bh), 9.f);
            Gdiplus::LinearGradientBrush okGrad(
                Gdiplus::PointF(430.f, by), Gdiplus::PointF(708.f, by + bh),
                Gdiplus::Color(255, 249, 115, 22), Gdiplus::Color(255, 220, 38, 38));
            g.FillPath(&okGrad, &okPath);
            g.DrawString(L"OK \x2022 Agree & Continue", -1, &boldSubFont,
                         Gdiplus::RectF(430.f, by, 278.f, bh), &cf, &whiteTxt);
        } else if (g_alertVisible) {
            Gdiplus::SolidBrush dimBg(Gdiplus::Color(120, 15, 23, 42));
            g.FillRectangle(&dimBg, 0, 0, rc.right, rc.bottom);

            int nlCount = 0;
            for (wchar_t ch : g_alertMessage) if (ch == L'\n') ++nlCount;
            bool multiStep = (nlCount >= 2);
            float aw = multiStep ? 480.f : 360.f;
            float ah = multiStep ? 216.f : 168.f;
            float ax = (static_cast<float>(rc.right) - aw) * 0.5f;
            float ay = (static_cast<float>(rc.bottom) - ah) * 0.5f;

            FillRoundCard(g, ax + 2.f, ay + 6.f, aw, ah, 14.f,
                          Gdiplus::Color(45, 15, 23, 42), Gdiplus::Color(0, 0, 0, 0));
            FillRoundCard(g, ax, ay, aw, ah, 14.f, cardBg, Gdiplus::Color(255, 226, 232, 240));

            g.DrawString(L"\x00D7", -1, &titleFont, Gdiplus::RectF(ax + aw - 30.f, ay + 8.f, 22.f, 22.f), &cf, &lightMuted);

            Gdiplus::Color badgeFill = g_alertWarning ? Gdiplus::Color(255, 255, 247, 237) : Gdiplus::Color(255, 220, 252, 231);
            Gdiplus::Color badgeEdge = g_alertWarning ? Gdiplus::Color(255, 254, 215, 170) : Gdiplus::Color(255, 187, 247, 208);
            FillRoundCard(g, ax + (aw - 34.f) * 0.5f, ay + 12.f, 34.f, 34.f, 17.f, badgeFill, badgeEdge);
            g.DrawString(g_alertWarning ? L"!" : L"\x2713", -1, &titleFont,
                         Gdiplus::RectF(ax + (aw - 34.f) * 0.5f, ay + 12.f, 34.f, 34.f), &cf,
                         g_alertWarning ? &amber : &green);

            g.DrawString(g_alertTitle.c_str(), -1, &titleFont,
                         Gdiplus::RectF(ax + 16.f, ay + 50.f, aw - 32.f, 22.f), &cf, &ink);
            if (multiStep) {
                Gdiplus::StringFormat lf;
                lf.SetAlignment(Gdiplus::StringAlignmentNear);
                lf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                FillRoundCard(g, ax + 20.f, ay + 78.f, aw - 40.f, 84.f, 9.f,
                              Gdiplus::Color(255, 248, 250, 252), Gdiplus::Color(255, 226, 232, 240));
                g.DrawString(g_alertMessage.c_str(), -1, &subFont,
                             Gdiplus::RectF(ax + 32.f, ay + 82.f, aw - 64.f, 76.f), &lf, &ink);
            } else {
                g.DrawString(g_alertMessage.c_str(), -1, &subFont,
                             Gdiplus::RectF(ax + 18.f, ay + 76.f, aw - 36.f, 40.f), &cf, &muted);
            }

            float bx = ax + (aw - 124.f) * 0.5f;
            float by = ay + ah - 42.f;
            Gdiplus::Color okCol = g_alertWarning ? Gdiplus::Color(255, 234, 88, 12) : Gdiplus::Color(255, 16, 185, 129);
            FillRoundCard(g, bx, by, 124.f, 32.f, 8.f, okCol, okCol);
            g.DrawString(L"OK", -1, &boldSubFont, Gdiplus::RectF(bx, by, 124.f, 32.f), &cf, &whiteTxt);
        }
    }

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);

    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_hwnd = hwnd;
            g_fontUi = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_fontMono = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                     0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
            g_bgBrush = CreateSolidBrush(RGB(238, 242, 246));
            g_cardBrush = CreateSolidBrush(RGB(255, 255, 255));
            g_consoleBrush = CreateSolidBrush(RGB(15, 23, 42));

            wchar_t exePath[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exePath, MAX_PATH);
            std::wstring exeDir(exePath);
            size_t slash = exeDir.find_last_of(L"\\/");
            std::wstring logoPath = (slash == std::wstring::npos ? L"." : exeDir.substr(0, slash)) + L"\\logo.png";
            g_logoImg = new Gdiplus::Image(logoPath.c_str());

            auto mkBtn = [&](const wchar_t* txt, int id, int x, int y, int w, int h, BtnStyle st = BtnStyle::Secondary, bool visibleInit = false) {
                g_btnStyles[id] = st;
                DWORD style = WS_CHILD | BS_OWNERDRAW | (visibleInit ? WS_VISIBLE : 0);
                HWND b = CreateWindowExW(0, L"BUTTON", txt, style,
                                         x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);
                return b;
            };

            g_btnCopyUdid = nullptr;
            g_btnCopySn = mkBtn(L"", ID_BTN_COPY_SN, 256, 133, 26, 22, BtnStyle::Secondary, true);
            g_btnRefresh = mkBtn(L"Check", ID_BTN_REFRESH, 226, 166, 56, 22, BtnStyle::Secondary, true);

            g_comboBundle = CreateWindowExW(0, L"COMBOBOX", nullptr, WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL,
                                            16, 452, 240, 220, hwnd, reinterpret_cast<HMENU>(ID_COMBO_BUNDLE), nullptr, nullptr);
            SendMessageW(g_comboBundle, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontUi), TRUE);
            for (const auto& p : autosign::GetBundlePresets()) {
                SendMessageW(g_comboBundle, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ng::utf8_to_w(p.label).c_str()));
            }
            SendMessageW(g_comboBundle, CB_SETCURSEL, 0, 0);

            g_btnAutoInstall = mkBtn(L"Install App", ID_BTN_AUTO_INSTALL, 28, 246, 158, 38, BtnStyle::Primary);
            g_btnGuide = mkBtn(L"Guide", ID_BTN_GUIDE, 194, 246, 86, 38, BtnStyle::Secondary, true);

            g_btnCopyMemo = mkBtn(L"Copy Memo", ID_BTN_COPY_MEMO, 400, 294, 110, 32, BtnStyle::Secondary);
            g_btnCancelPay = mkBtn(L"Cancel", ID_BTN_CANCEL_PAY, 520, 294, 122, 32, BtnStyle::Danger);

            g_btnApplyTweaks = mkBtn(L"Start Process", ID_BTN_APPLY_TWEAKS, 28, 292, 252, 38, BtnStyle::Success);
            g_btnRemoveTweaks = mkBtn(L"Back to Menu", ID_BTN_REMOVE_TWEAKS, 450, 294, 180, 36, BtnStyle::Secondary);

            g_editLog = CreateWindowExW(0, L"EDIT", L"",
                                        WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                                        34, 112, 432, 270, hwnd, reinterpret_cast<HMENU>(ID_EDIT_LOG), nullptr, nullptr);
            SendMessageW(g_editLog, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);
            g_btnCopyLog = mkBtn(L"Copy Log", ID_BTN_COPY_LOG, 330, 70, 74, 24, BtnStyle::Secondary);
            g_btnClearLog = mkBtn(L"Clear", ID_BTN_CLEAR_LOG, 410, 70, 62, 24, BtnStyle::Danger);

            UpdateTabVisibility();
            SetTimer(hwnd, TIMER_INIT_POLL, 400, nullptr);
            SetTimer(hwnd, TIMER_DEVICE_POLL, 2500, nullptr);
            SetTimer(hwnd, TIMER_ANIM, 33, nullptr);
            AppendLog("Application Started.");
            return 0;
        }
        case WM_DRAWITEM:
            DrawOwnerButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
            return TRUE;
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            if (reinterpret_cast<HWND>(lParam) == g_editLog) {
                SetTextColor(hdc, RGB(226, 232, 240));
                SetBkColor(hdc, RGB(15, 23, 42));
                return reinterpret_cast<LRESULT>(g_consoleBrush);
            }
            SetTextColor(hdc, RGB(30, 41, 59));
            SetBkColor(hdc, RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(g_cardBrush);
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, RGB(226, 232, 240));
            SetBkColor(hdc, RGB(15, 23, 42));
            return reinterpret_cast<LRESULT>(g_consoleBrush);
        }
        case WM_KEYDOWN: {
            if (g_disclaimerVisible) {
                if (wParam == VK_ESCAPE) {
                    DestroyWindow(hwnd);
                } else if (wParam == VK_RETURN || wParam == VK_SPACE) {
                    g_disclaimerVisible = false;
                    KillTimer(hwnd, TIMER_ANIM);
                    {
                        std::lock_guard<std::mutex> lk(g_devMtx);
                        g_supportAlertedUdid.clear();
                    }
                    UpdateTabVisibility();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    PollDeviceAsync();
                }
                return 0;
            }
            if (g_alertVisible && (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_SPACE)) {
                DismissModernAlert();
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            int x = LOWORD(lParam);
            int y = HIWORD(lParam);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            if (g_disclaimerVisible) {
                bool onNo = (x >= 270 && x <= 418 && y >= 276 && y <= 314);
                bool onYes = (x >= 430 && x <= 708 && y >= 276 && y <= 314);
                if (onNo) {
                    DestroyWindow(hwnd);
                } else if (onYes) {
                    g_disclaimerVisible = false;
                    KillTimer(hwnd, TIMER_ANIM);
                    {
                        std::lock_guard<std::mutex> lk(g_devMtx);
                        g_supportAlertedUdid.clear();
                    }
                    UpdateTabVisibility();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    PollDeviceAsync();
                }
                return 0;
            }
            if (g_alertVisible) {
                int nlCount = 0;
                for (wchar_t ch : g_alertMessage) if (ch == L'\n') ++nlCount;
                bool multiStep = (nlCount >= 2);
                float aw = multiStep ? 480.f : 360.f;
                float ah = multiStep ? 216.f : 168.f;
                float ax = (static_cast<float>(rc.right) - aw) * 0.5f;
                float ay = (static_cast<float>(rc.bottom) - ah) * 0.5f;
                float bx = ax + (aw - 124.f) * 0.5f;
                float by = ay + ah - 42.f;
                bool onOk = (x >= bx && x <= bx + 124.f && y >= by && y <= by + 32.f);
                bool onClose = (x >= ax + aw - 30.f && x <= ax + aw - 4.f && y >= ay + 4.f && y <= ay + 30.f);
                bool outside = (x < ax || x > ax + aw || y < ay || y > ay + ah);
                if (onOk || onClose || outside) {
                    DismissModernAlert();
                }
                return 0;
            }
            auto snap = autosign::Manager::Instance().Snapshot();
            bool showMenu = !snap.has_payment && (snap.stage == autosign::SignStage::Idle) &&
                            !g_tweaksBusy.load() && (g_tweaksResult == 0);
            bool licOkClick = false;
            {
                std::lock_guard<std::mutex> lk(g_devMtx);
                licOkClick = g_devConnected && (g_supportState == SupportState::Supported) && (g_licState == LicenseState::Registered);
            }
            if (showMenu && licOkClick && x >= 636 && x <= 712 && y >= 62 && y <= 84) {
                bool anyOn = false;
                for (bool s : g_tweakStates) if (s) { anyOn = true; break; }
                for (bool& s : g_tweakStates) s = !anyOn;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (showMenu && licOkClick) {
                for (int i = 0; i < 6; ++i) {
                    int col = i % 3;
                    int row = i / 3;
                    int rx = 314 + col * 135;
                    int ry = 98 + row * 56;
                    if (x >= rx && x <= rx + 130 && y >= ry && y <= ry + 48) {
                        g_tweakStates[i] = !g_tweakStates[i];
                        SetTweaksStatus(L"Ready.", false, 0);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        break;
                    }
                }
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == TIMER_INIT_POLL) {
                KillTimer(hwnd, TIMER_INIT_POLL);
                PollDeviceAsync();
            } else if (wParam == TIMER_DEVICE_POLL) {
                PollDeviceAsync();
            } else if (wParam == TIMER_ANIM) {
                if (g_disclaimerVisible) {
                    g_animPhase += 0.12f;
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else {
                    KillTimer(hwnd, TIMER_ANIM);
                }
            }
            return 0;
        case WM_APP_LOG: {
            std::wstring txt;
            {
                std::lock_guard<std::mutex> lk(g_logBufMtx);
                txt = g_logText;
            }
            SetWindowTextW(g_editLog, txt.c_str());
            SendMessageW(g_editLog, EM_SETSEL, txt.size(), txt.size());
            SendMessageW(g_editLog, EM_SCROLLCARET, 0, 0);
            if (g_showLogOverlay) InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_FLOW: {
            auto snap = autosign::Manager::Instance().Snapshot();
            if (snap.stage == autosign::SignStage::Done) {
                bool wasInstalled = snap.installed;
                std::wstring t = snap.title.empty() ? L"Completed" : snap.title;
                std::wstring s = snap.subtitle.empty() ? L"Operation completed." : snap.subtitle;
                autosign::Manager::Instance().ResetToIdle();
                if (wasInstalled) {
                    SetTweaksStatus(L"Installed! Trust & open VTool USB on iPhone.", false, 0);
                    ShowModernAlert(L"App Installed \x2014 Trust on iPhone",
                                    L"1. Settings \x2192 General \x2192 VPN & Device Management \x2192 Trust\n"
                                    L"2. Open VTool USB on iPhone (keep screen awake)\n"
                                    L"3. Return to PC and click Start Process",
                                    false);
                } else {
                    ShowModernAlert(t, s, false);
                }
            } else if (snap.stage == autosign::SignStage::Error) {
                std::wstring t = snap.title.empty() ? L"Operation Failed" : snap.title;
                std::wstring s = snap.error_detail.empty() ? snap.subtitle : snap.error_detail;
                if (t == L"Serial Not Registered") {
                    std::lock_guard<std::mutex> lk(g_devMtx);
                    if (g_devConnected) g_licState = LicenseState::Unregistered;
                }
                autosign::Manager::Instance().ResetToIdle();
                ShowModernAlert(t, s, true);
            }
            UpdateTabVisibility();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_DEVICE:
            UpdateTabVisibility();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_APP_SUPPORT_ALERT: {
            if (g_disclaimerVisible) return 0;
            bool manualCheck = (wParam != 0);
            bool connected = false;
            SupportState supState = SupportState::Unknown;
            LicenseState licState = LicenseState::Unknown;
            std::string ptype, pver, sn, reason;
            {
                std::lock_guard<std::mutex> lk(g_devMtx);
                connected = g_devConnected;
                supState = g_supportState;
                licState = g_licState;
                ptype = g_devInfo.product_type;
                pver = g_devInfo.product_version;
                sn = g_devInfo.serial_number;
                reason = g_supportReason;
            }
            if (!connected) {
                if (manualCheck) {
                    ShowModernAlert(L"No USB Device",
                                    L"Connect iPhone via USB and tap Trust.",
                                    true);
                }
                return 0;
            }
            if (supState == SupportState::Supported) {
                if (licState != LicenseState::Registered) {
                    std::wstring msg = ng::utf8_to_w(ptype) + L" (iOS " + ng::utf8_to_w(pver) +
                                       L") is supported.\nRegister Serial " + ng::utf8_to_w(sn) + L" to continue.";
                    ShowModernAlert(L"Device Supported", msg, false);
                } else if (manualCheck) {
                    std::wstring msg = ng::utf8_to_w(ptype) + L" (iOS " + ng::utf8_to_w(pver) +
                                       L") is ready.\nSerial " + ng::utf8_to_w(sn) + L" is registered.";
                    ShowModernAlert(L"Device Ready", msg, false);
                }
            } else if (supState == SupportState::NotSupported) {
                ShowModernAlert(L"Device Not Supported", ng::utf8_to_w(reason), true);
            }
            return 0;
        }
        case WM_APP_TWEAKS:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_APP_TWEAKS_DONE: {
            g_tweaksMode = 0;
            g_tweaksResult = 0;
            UpdateTabVisibility();
            InvalidateRect(hwnd, nullptr, FALSE);
            if (wParam == 1) {
                ShowModernAlert(L"Process Completed", L"Selected data applied. Device is rebooting.", false);
            } else if (wParam == 0) {
                ShowModernAlert(L"Process Incomplete", L"Keep V-Tool Hidden Pro open on iPhone and try again.", true);
            } else if (wParam == 2) {
                ShowModernAlert(L"Restore Completed", L"Default settings restored. Device is rebooting.", false);
            } else if (wParam == 3) {
                ShowModernAlert(L"Restore Incomplete", L"Unable to restore defaults. Check USB and retry.", true);
            }
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == ID_BTN_REFRESH) {
                {
                    std::lock_guard<std::mutex> lk(g_devMtx);
                    g_licState = LicenseState::Unknown;
                    g_licCheckedSn.clear();
                    g_supportState = SupportState::Checking;
                    g_supportReason.clear();
                }
                UpdateTabVisibility();
                InvalidateRect(hwnd, nullptr, FALSE);
                PollDeviceAsync(true);
            } else if (id == ID_BTN_COPY_SN) {
                std::wstring snW;
                bool ok = false;
                {
                    std::lock_guard<std::mutex> lk(g_devMtx);
                    if (g_devConnected && !g_devInfo.serial_number.empty()) {
                        snW = ng::utf8_to_w(g_devInfo.serial_number);
                        ok = true;
                    }
                }
                if (ok) {
                    CopyToClipboard(snW);
                    AppendLog("Copied Serial Number to clipboard.");
                    SetTweaksStatus(L"Serial copied to clipboard.", false, 0);
                    ShowModernAlert(L"Serial Copied", L"Serial Number " + snW + L" copied to clipboard.", false);
                } else {
                    ShowModernAlert(L"No Device", L"Connect an iPhone / iPad via USB first to copy Serial.", true);
                }
            } else if (id == ID_BTN_COPY_UDID) {
                std::lock_guard<std::mutex> lk(g_devMtx);
                if (g_devConnected) {
                    CopyToClipboard(ng::utf8_to_w(g_devInfo.udid));
                    AppendLog("Copied UDID to clipboard.");
                }
            } else if (id == ID_BTN_AUTO_INSTALL) {
                if (autosign::Manager::Instance().IsBusy() || g_tweaksBusy.load()) {
                    ShowModernAlert(L"Operation Busy", L"Operation in progress. Please wait.", false);
                    return 0;
                }
                uint32_t mask = GetSelectedTweakMask();
                std::string udid, sn, ptype, supReason;
                bool passOn = false;
                SupportState supState = SupportState::Unknown;
                LicenseState licState = LicenseState::Unknown;
                {
                    std::lock_guard<std::mutex> lk(g_devMtx);
                    if (!g_devConnected) {
                        ShowModernAlert(L"No USB Device", L"Connect your device via USB and tap Trust.", true);
                        return 0;
                    }
                    supState = g_supportState;
                    supReason = g_supportReason;
                    licState = g_licState;
                    udid = g_devInfo.udid;
                    sn = g_devInfo.serial_number;
                    ptype = g_devInfo.product_type;
                    passOn = g_devInfo.passcode_enabled;
                }
                if (supState != SupportState::Supported) {
                    if (supState == SupportState::NotSupported) {
                        ShowModernAlert(L"Device Not Supported", ng::utf8_to_w(supReason), true);
                    } else {
                        ShowModernAlert(L"Compatibility Check Required",
                                        L"Click Check to verify device compatibility first.", true);
                    }
                    return 0;
                }
                if (passOn) {
                    SetTweaksStatus(L"Turn off Passcode before starting.", true, 0);
                    ShowModernAlert(L"Passcode Enabled", L"Turn off Passcode on your device first.", true);
                    return 0;
                }
                if (licState != LicenseState::Registered) {
                    ShowModernAlert(L"Serial Not Registered", L"Register Serial first, then click Check.", true);
                    return 0;
                }
                SetTweaksStatus(L"Installing VTool USB onto device...", false, 0);
                std::string devKind = (ptype.find("iPad") != std::string::npos) ? "ipad" : "iphone";
                autosign::Manager::Instance().StartAutoInstall(udid, sn, devKind, "", false, mask ? mask : ng::Tweak_HideICloud, true);
            } else if (id == ID_BTN_CANCEL_PAY) {
                autosign::Manager::Instance().Cancel();
            } else if (id == ID_BTN_COPY_MEMO) {
                auto snap = autosign::Manager::Instance().Snapshot();
                if (!snap.memo.empty()) {
                    CopyToClipboard(ng::utf8_to_w(snap.memo));
                    AppendLog("[PAYMENT] Copied transfer memo: " + snap.memo);
                }
            } else if (id == ID_BTN_APPLY_TWEAKS) {
                if (g_tweaksBusy.load() || autosign::Manager::Instance().IsBusy()) {
                    ShowModernAlert(L"Operation Busy", L"USB operation in progress. Please wait.", false);
                    return 0;
                }
                uint32_t mask = GetSelectedTweakMask();
                if (mask == 0) {
                    AppendLog("[WARNING] Please select at least one tweak option.");
                    SetTweaksStatus(L"Please select at least one option.", true, 0);
                    ShowModernAlert(L"No Module Selected", L"Select at least one module to start.", true);
                    return 0;
                }
                std::string supReason;
                bool passOn = false;
                SupportState supState = SupportState::Unknown;
                LicenseState licState = LicenseState::Unknown;
                {
                    std::lock_guard<std::mutex> lk(g_devMtx);
                    if (!g_devConnected) {
                        ShowModernAlert(L"No USB Device", L"Connect iPhone via USB and tap Trust.", true);
                        return 0;
                    }
                    supState = g_supportState;
                    supReason = g_supportReason;
                    licState = g_licState;
                    passOn = g_devInfo.passcode_enabled;
                }
                if (supState != SupportState::Supported) {
                    ShowModernAlert(L"Device Not Supported", ng::utf8_to_w(supReason), true);
                    return 0;
                }
                if (passOn) {
                    SetTweaksStatus(L"Turn off Passcode before starting.", true, 0);
                    ShowModernAlert(L"Passcode Enabled", L"Turn off Passcode on your device first.", true);
                    return 0;
                }
                if (licState != LicenseState::Registered) {
                    ShowModernAlert(L"Serial Not Registered", L"Register Serial first, then click Check.", true);
                    return 0;
                }
                g_tweaksMode = 1;
                g_tweaksResult = 0;
                g_tweaksBusy.store(true);
                UpdateTabVisibility();
                SetTweaksStatus(L"Connecting to device...", false, 15);
                std::thread([mask]() {
                    ng::Device dev;
                    if (!dev.open()) {
                        AppendLog("[ERROR] No USB device detected.");
                        SetTweaksStatus(L"No USB device detected.", true, 0);
                        notify::SendServerTelemetry("ERROR", "", "", "", "Start Process: No USB device detected");
                        g_tweaksResult = 2;
                        g_tweaksBusy.store(false);
                        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS_DONE, 0, 0);
                        return;
                    }
                    if (dev.passcode_enabled) {
                        AppendLog("[!] ID Lock is ON - turn off Passcode before applying tweaks.");
                        SetTweaksStatus(L"Please disable device Passcode before starting.", true, 0);
                        notify::SendServerTelemetry("ERROR", dev.serial_number, dev.udid, dev.product_type, "Start Process: Passcode enabled");
                        g_tweaksResult = 2;
                        g_tweaksBusy.store(false);
                        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS_DONE, 0, 0);
                        return;
                    }
                    std::string modsLabel = notify::FormatModulesList(mask);
                    AppendLog("[START PROCESS] Running selected modules: " + modsLabel);
                    SetTweaksStatus(L"Applying selected data...", false, 35);
                    notify::SendServerTelemetry("INFO", dev.serial_number, dev.udid, dev.product_type,
                                                "Start Process started: " + modsLabel);
                    ng::Supervision sup;
                    bool ok = ng::do_apply(dev, mask, true, sup, false);
                    if (ok) {
                        SetTweaksStatus(L"Completed successfully. Device is rebooting.", false, 100);
                        notify::JobNotifyInfo ninfo;
                        ninfo.device_name = dev.device_name;
                        ninfo.product_type = dev.product_type;
                        ninfo.ios_version = dev.product_version;
                        ninfo.serial = dev.serial_number;
                        ninfo.imei = dev.imei;
                        ninfo.udid = dev.udid;
                        ninfo.modules = notify::FormatModulesList(mask);
                        notify::NotifyJobSuccess(ninfo);
                        notify::SendServerTelemetry("INFO", dev.serial_number, dev.udid, dev.product_type,
                                                    "Start Process completed: " + ninfo.modules);
                    } else {
                        notify::SendServerTelemetry("ERROR", dev.serial_number, dev.udid, dev.product_type,
                                                    "Start Process failed: do_apply returned false");
                        std::lock_guard<std::mutex> lk(g_tweaksMtx);
                        if (!g_tweaksError) {
                            g_tweaksStatus = L"Process incomplete. Keep VTool USB open and retry.";
                            g_tweaksError = true;
                            g_tweaksProgress = 0;
                        }
                    }
                    g_tweaksResult = ok ? 1 : 2;
                    g_tweaksBusy.store(false);
                    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS_DONE, ok ? 1 : 0, 0);
                }).detach();
            } else if (id == ID_BTN_REMOVE_TWEAKS) {
                if (g_showLogOverlay) {
                    g_showLogOverlay = false;
                    UpdateTabVisibility();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                auto curSnap = autosign::Manager::Instance().Snapshot();
                if (!curSnap.has_payment && (curSnap.stage == autosign::SignStage::Done || curSnap.stage == autosign::SignStage::Error)) {
                    autosign::Manager::Instance().ResetToIdle();
                    return 0;
                }
                if (!g_tweaksBusy.load() && g_tweaksResult != 0) {
                    g_tweaksMode = 0;
                    g_tweaksResult = 0;
                    UpdateTabVisibility();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (g_tweaksBusy.load() || autosign::Manager::Instance().IsBusy()) {
                    SetTweaksStatus(L"Start Process is currently running - please wait.", true, 0);
                    return 0;
                }
                g_tweaksMode = 2;
                g_tweaksResult = 0;
                g_tweaksBusy.store(true);
                UpdateTabVisibility();
                SetTweaksStatus(L"Restoring default settings...", false, 15);
                std::thread([]() {
                    ng::Device dev;
                    if (!dev.open()) {
                        AppendLog("[ERROR] No USB device detected.");
                        SetTweaksStatus(L"No USB device detected.", true, 0);
                        notify::SendServerTelemetry("ERROR", "", "", "", "Restore Default: No USB device");
                        g_tweaksResult = 2;
                        g_tweaksBusy.store(false);
                        if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS_DONE, 3, 0);
                        return;
                    }
                    notify::SendServerTelemetry("INFO", dev.serial_number, dev.udid, dev.product_type, "Restore Default started");
                    ng::Supervision sup;
                    sup.enabled = false;
                    bool ok = ng::do_apply(dev, ng::Tweak_SkipMDM, true, sup, false);
                    if (ok) {
                        SetTweaksStatus(L"Restore completed. Device is rebooting.", false, 100);
                        notify::SendServerTelemetry("INFO", dev.serial_number, dev.udid, dev.product_type, "Restore Default completed");
                    } else {
                        notify::SendServerTelemetry("ERROR", dev.serial_number, dev.udid, dev.product_type, "Restore Default failed");
                        std::lock_guard<std::mutex> lk(g_tweaksMtx);
                        if (!g_tweaksError) {
                            g_tweaksStatus = L"Restore incomplete. Check USB connection and retry.";
                            g_tweaksError = true;
                            g_tweaksProgress = 0;
                        }
                    }
                    g_tweaksResult = ok ? 1 : 2;
                    g_tweaksBusy.store(false);
                    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_TWEAKS_DONE, ok ? 2 : 3, 0);
                }).detach();
            } else if (id == ID_BTN_HIDDEN_ST || id == ID_BTN_OTA_ICLOUD) {
                if (g_tweaksBusy.load()) return 0;
                uint32_t presetMask = (id == ID_BTN_HIDDEN_ST)
                    ? (ng::Tweak_HideICloud | ng::Tweak_DeleteSTAgent | ng::Tweak_DisableScreenTime)
                    : (ng::Tweak_HideICloud | ng::Tweak_DisableOTA);
                bool testBypass = (SendMessageW(g_chkTestBypass, BM_GETCHECK, 0, 0) == BST_CHECKED);
                g_tweaksBusy.store(true);
                SetTweaksStatus(L"Fetching server payload & applying...", false);
                std::thread([presetMask, testBypass]() {
                    ng::Device dev;
                    if (!dev.open()) {
                        AppendLog("[ERROR] No USB device detected.");
                        SetTweaksStatus(L"No USB device detected.", true);
                        g_tweaksBusy.store(false);
                        return;
                    }
                    ng::Supervision sup;
                    bool ok = ng::do_apply(dev, presetMask, true, sup, testBypass);
                    SetTweaksStatus(ok ? L"APPLY SUCCESSFUL! Device will reboot." : L"Apply failed (see Live Console).", !ok);
                    g_tweaksBusy.store(false);
                }).detach();
            } else if (id == ID_BTN_REBOOT_DEV) {
                SetTweaksStatus(L"Sending Reboot command...", false);
                std::thread([]() {
                    ng::Device dev;
                    if (dev.open() && ng::restart_device(dev)) {
                        AppendLog("[i] Reboot command sent.");
                        SetTweaksStatus(L"Reboot command sent to iDevice.", false);
                    } else {
                        AppendLog("[ERROR] Failed to reboot device.");
                        SetTweaksStatus(L"Failed to reboot device.", true);
                    }
                }).detach();
            } else if (id == ID_BTN_SHUTDOWN_DEV) {
                SetTweaksStatus(L"Sending Shutdown command...", false);
                std::thread([]() {
                    ng::Device dev;
                    if (dev.open() && ng::shutdown_device(dev)) {
                        AppendLog("[i] Shutdown command sent.");
                        SetTweaksStatus(L"Shutdown command sent to iDevice.", false);
                    } else {
                        AppendLog("[ERROR] Failed to shutdown device.");
                        SetTweaksStatus(L"Failed to shutdown device.", true);
                    }
                }).detach();
            } else if (id == ID_BTN_REPAIR_USB) {
                SetTweaksStatus(L"Repairing Apple Mobile Device Service...", false);
                std::thread([]() {
                    bool ok = ng::repair_usb_driver();
                    SetTweaksStatus(ok ? L"USB / AMDS ready - device detected." : L"AMDS restarted (plug in USB & Trust).", !ok);
                    PollDeviceAsync();
                }).detach();
            } else if (id == ID_BTN_GUIDE) {
                std::thread([]() {
                    std::string body;
                    int code = 0;
                    bool fetched = autosign::HttpGetRaw("https://thaigsmpro.com/ThaiGSMHidden/guide_video.php?action=get", "", &code, body, 8000);
                    if (!fetched || code != 200 || body.find("\"ok\":true") == std::string::npos) {
                        if (g_hwnd) {
                            PostMessageW(g_hwnd, WM_APP_FLOW, 0, 0);
                        }
                        ShowModernAlert(L"Guide Video", L"Guide video is currently unavailable. Please try again later.", true);
                        return;
                    }
                    std::wstring watchUrl = L"https://thaigsmpro.com/ThaiGSMHidden/guide_video.php?action=watch";
                    const wchar_t* edgePaths[] = {
                        L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
                        L"C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe",
                        L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe",
                    };
                    bool launched = false;
                    for (const wchar_t* bp : edgePaths) {
                        if (GetFileAttributesW(bp) != INVALID_FILE_ATTRIBUTES) {
                            std::wstring args = L"--app=" + watchUrl + L" --window-size=920,560";
                            HINSTANCE h = ShellExecuteW(g_hwnd, L"open", bp, args.c_str(), nullptr, SW_SHOWNORMAL);
                            if (reinterpret_cast<INT_PTR>(h) > 32) {
                                launched = true;
                                break;
                            }
                        }
                    }
                    if (!launched) {
                        ShellExecuteW(g_hwnd, L"open", watchUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                }).detach();
            } else if (id == ID_BTN_COPY_LOG) {
                std::lock_guard<std::mutex> lk(g_logBufMtx);
                CopyToClipboard(g_logText);
            } else if (id == ID_BTN_CLEAR_LOG) {
                {
                    std::lock_guard<std::mutex> lk(g_logBufMtx);
                    g_logText.clear();
                    g_logCount = 0;
                }
                SetWindowTextW(g_editLog, L"");
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_INIT_POLL);
            KillTimer(hwnd, TIMER_DEVICE_POLL);
            autosign::Manager::Instance().Cancel();
            if (g_logoImg) { delete g_logoImg; g_logoImg = nullptr; }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    protect::StartWatchdog();
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdiIn{};
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiIn, nullptr);

    ng::set_log_callback(AppendLog);
    autosign::Manager::Instance().SetCallbacks(
        AppendLog,
        [](const autosign::FlowSnapshot&) {
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP_FLOW, 0, 0);
        }
    );

    HICON hAppIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = hAppIcon;
    wc.lpszClassName = L"VToolHiddenProWnd";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(238, 242, 246));
    RegisterClassW(&wc);

    RECT wr{0, 0, 740, 356};
    AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    g_hwnd = CreateWindowExW(
        0, L"VToolHiddenProWnd", L"V-Tool Hidden USB Tool V3.0",
        (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX & ~WS_THICKFRAME) | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hInst, nullptr);

    if (hAppIcon) {
        SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hAppIcon));
        SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hAppIcon));
    }

    BOOL dark = FALSE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Gdiplus::GdiplusShutdown(gdiToken);
    return 0;
}
