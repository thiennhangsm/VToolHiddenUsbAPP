#include "protect.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <intrin.h>
#include <cwctype>
#include <string>
#include <thread>

#pragma comment(lib, "advapi32.lib")

namespace protect {
namespace {

using NtQueryInformationProcessFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
using NtSetInformationThreadFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG);

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

bool ContainsAny(const std::wstring& hay, const wchar_t* const* needles, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (hay.find(needles[i]) != std::wstring::npos) return true;
    }
    return false;
}

bool CheckDebuggerAPIs() {
    if (IsDebuggerPresent()) return true;

    BOOL remoteDbg = FALSE;
    if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &remoteDbg) && remoteDbg) {
        return true;
    }

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll) {
        auto ntQuery = reinterpret_cast<NtQueryInformationProcessFn>(
            GetProcAddress(ntdll, "NtQueryInformationProcess"));
        if (ntQuery) {
            DWORD_PTR debugPort = 0;
            if (ntQuery(GetCurrentProcess(), 7 /* ProcessDebugPort */, &debugPort, sizeof(debugPort), nullptr) == 0 && debugPort != 0) {
                return true;
            }
            HANDLE debugObj = nullptr;
            if (ntQuery(GetCurrentProcess(), 30 /* ProcessDebugObjectHandle */, &debugObj, sizeof(debugObj), nullptr) == 0 && debugObj != nullptr) {
                return true;
            }
            ULONG debugFlags = 1;
            if (ntQuery(GetCurrentProcess(), 31 /* ProcessDebugFlags */, &debugFlags, sizeof(debugFlags), nullptr) == 0 && debugFlags == 0) {
                return true;
            }
        }
    }

    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (GetThreadContext(GetCurrentThread(), &ctx)) {
        if (ctx.Dr0 != 0 || ctx.Dr1 != 0 || ctx.Dr2 != 0 || ctx.Dr3 != 0) {
            return true;
        }
    }
    return false;
}

bool CheckVMGuest() {
    // 1. CPUID hypervisor vendor check (excludes "Microsoft Hv" to avoid false positives on Win11 WSL2/VBS hosts)
    int cpuInfo[4]{};
    __cpuid(cpuInfo, 1);
    if ((cpuInfo[2] & (1 << 31)) != 0) {
        int hvInfo[4]{};
        __cpuid(hvInfo, 0x40000000);
        char vendor[13]{};
        std::memcpy(vendor + 0, &hvInfo[1], 4);
        std::memcpy(vendor + 4, &hvInfo[2], 4);
        std::memcpy(vendor + 8, &hvInfo[3], 4);
        std::string v(vendor);
        if (v == "VMwareVMware" || v == "VBoxVBoxVBox" || v == "KVMKVMKVM" ||
            v == "TCGTCGTCGTCG" || v == "prl hyperv  " || v == "XenVMMXenVMM" ||
            v == "bhyve bhyve ") {
            return true;
        }
    }

    // 2. BIOS / System registry strings
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        const wchar_t* vmKeys[] = {L"vmware", L"virtualbox", L"vbox", L"qemu", L"bochs", L"parallels", L"xen"};
        for (const wchar_t* valName : {L"SystemManufacturer", L"SystemProductName", L"BIOSVendor"}) {
            wchar_t buf[256]{};
            DWORD sz = sizeof(buf);
            if (RegQueryValueExW(hKey, valName, nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS) {
                std::wstring lower = ToLowerW(buf);
                if (ContainsAny(lower, vmKeys, sizeof(vmKeys) / sizeof(vmKeys[0]))) {
                    RegCloseKey(hKey);
                    return true;
                }
            }
        }
        RegCloseKey(hKey);
    }

    return false;
}

bool CheckLocalProxyOrSniffers() {
    // 1. Check WinINet local debugging proxy (127.0.0.1 / localhost / common proxy ports)
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD proxyEnable = 0;
        DWORD sz = sizeof(proxyEnable);
        if (RegQueryValueExW(hKey, L"ProxyEnable", nullptr, nullptr, reinterpret_cast<LPBYTE>(&proxyEnable), &sz) == ERROR_SUCCESS && proxyEnable == 1) {
            wchar_t pbuf[512]{};
            DWORD psz = sizeof(pbuf);
            if (RegQueryValueExW(hKey, L"ProxyServer", nullptr, nullptr, reinterpret_cast<LPBYTE>(pbuf), &psz) == ERROR_SUCCESS) {
                std::wstring ps = ToLowerW(pbuf);
                const wchar_t* localNeedles[] = {L"127.0.0.1", L"localhost", L":8888", L":8080", L":8866", L":9090"};
                if (ContainsAny(ps, localNeedles, sizeof(localNeedles) / sizeof(localNeedles[0]))) {
                    RegCloseKey(hKey);
                    return true;
                }
            }
        }
        RegCloseKey(hKey);
    }

    // 2. Scan running processes for debuggers, VM guest tools, and HTTP proxy/packet sniffers
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;

    const wchar_t* blockedProcs[] = {
        // HTTP Proxy / Packet Sniffers
        L"fiddler", L"charles", L"mitmproxy", L"mitmdump", L"mitmweb",
        L"httpdebugger", L"wireshark", L"proxifier", L"burpsuite",
        L"reqable", L"httpanalyzer",
        // Debuggers / Unpackers / RE tools
        L"x64dbg", L"x32dbg", L"ollydbg", L"windbg", L"ida.exe", L"ida64.exe",
        L"idag", L"idaw", L"ghidra", L"cheatengine", L"processhacker",
        L"scylla", L"dnspy", L"pestudio", L"apimonitor",
        // VM Guest Agents
        L"vboxservice", L"vboxtray", L"vmtoolsd", L"vmwaretray", L"vmwareuser",
        L"qemu-ga", L"prl_tools"
    };

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            std::wstring exe = ToLowerW(pe.szExeFile);
            if (ContainsAny(exe, blockedProcs, sizeof(blockedProcs) / sizeof(blockedProcs[0]))) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

[[noreturn]] void TerminateCompromised() {
    __fastfail(1);
}

} // namespace

bool IsEnvironmentCompromised() {
    return CheckDebuggerAPIs() || CheckVMGuest() || CheckLocalProxyOrSniffers();
}

void HideCurrentThreadFromDebugger() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return;
    auto ntSet = reinterpret_cast<NtSetInformationThreadFn>(
        GetProcAddress(ntdll, "NtSetInformationThread"));
    if (ntSet) {
        ntSet(GetCurrentThread(), 0x11 /* ThreadHideFromDebugger */, nullptr, 0);
    }
}

void StartWatchdog() {
    HideCurrentThreadFromDebugger();
    if (IsEnvironmentCompromised()) {
        TerminateCompromised();
    }
    std::thread([]() {
        HideCurrentThreadFromDebugger();
        for (;;) {
            if (IsEnvironmentCompromised()) {
                TerminateCompromised();
            }
            Sleep(2500);
        }
    }).detach();
}

} // namespace protect
