#include "tweaks.hpp"
#include "autosign.hpp"
#include "obf.hpp"
#include "util.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace ng {

std::string get_server_base_url() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring dir(exePath);
    size_t pos = dir.find_last_of(L"\\/");
    dir = (pos == std::wstring::npos) ? L"." : dir.substr(0, pos);
    std::string cfgPath = w_to_utf8(dir + L"\\server.txt");
    std::vector<uint8_t> raw;
    if (read_file(cfgPath, raw) && !raw.empty()) {
        std::string s(raw.begin(), raw.end());
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '/')) {
            s.pop_back();
        }
        if (!s.empty()) return s;
    }
    return OBF("https://thaigsmpro.com/ThaiGSMHidden");
}

bool fetch_tweak_files_from_server(const std::string& server_base,
                                   uint32_t flags,
                                   const std::string& udid,
                                   const std::string& serial,
                                   const Supervision& sup,
                                   bool fmi_on,
                                   bool test_bypass,
                                   std::vector<TweakFile>& out_files,
                                   std::string& out_keybag_b64) {
    out_files.clear();
    out_keybag_b64.clear();
    if (flags == 0) return false;

    std::string base = server_base.empty() ? get_server_base_url() : server_base;
    while (!base.empty() && base.back() == '/') base.pop_back();

    std::string url = base + OBF("/tweaks_payload.php?action=fetch") +
        "&mask=" + std::to_string(flags) +
        "&udid=" + autosign::UrlEncode(udid) +
        "&sn=" + autosign::UrlEncode(serial) +
        "&sup=" + (sup.enabled ? "1" : "0") +
        "&fmi=" + (fmi_on ? "1" : "0") +
        "&test_bypass=" + (test_bypass ? "1" : "0");

    log("[i] Fetching tweak payload from server...");
    int httpCode = 0;
    std::string body;
    if (!autosign::HttpGetRaw(url, "Accept: application/json\r\nCache-Control: no-cache\r\n", &httpCode, body, 20000)) {
        log("[!] Cannot reach payload server: " + base);
        return false;
    }

    autosign::JsonVal root;
    if (!autosign::ParseJson(body, root) || !root.get("ok").as_bool(false)) {
        std::string err = root.get("error").as_str("Server rejected payload request");
        log("[!] Payload server error: " + err);
        return false;
    }

    out_keybag_b64 = root.get("keybag_b64").as_str();
    const auto& arr = root.get("files");
    if (arr.type != autosign::JsonVal::Array || arr.arr.empty()) {
        log("[!] Server returned 0 tweak files");
        return false;
    }

    for (const auto& item : arr.arr) {
        TweakFile tf;
        tf.method = item.get("method").as_str("mb2");
        tf.domain = item.get("domain").as_str();
        tf.rel_path = item.get("rel_path").as_str();
        tf.target_dir = item.get("target_dir").as_str();
        tf.leaf_name = item.get("leaf_name").as_str();
        tf.unlink_only = item.get("unlink_only").as_bool(false);
        tf.mode = static_cast<uint16_t>(item.get("mode").as_int(0100644));
        tf.uid = static_cast<uint32_t>(item.get("uid").as_int(501));
        tf.gid = static_cast<uint32_t>(item.get("gid").as_int(501));
        tf.data = base64_decode(item.get("data_b64").as_str());
        bool validAtc = (tf.method == "airtraffic" && !tf.target_dir.empty() && !tf.leaf_name.empty());
        bool validMb2 = (tf.method != "airtraffic" && !tf.domain.empty() && !tf.rel_path.empty());
        if (validAtc || validMb2) {
            logf("[payload] method=%s domain=%s rel=%s dir=%s leaf=%s bytes=%zu unlink=%d",
                 tf.method.c_str(), tf.domain.c_str(), tf.rel_path.c_str(),
                 tf.target_dir.c_str(), tf.leaf_name.c_str(), tf.data.size(), tf.unlink_only ? 1 : 0);
            out_files.push_back(std::move(tf));
        }
    }

    logf("[i] Downloaded %zu payload files from server", out_files.size());
    return !out_files.empty();
}

} // namespace ng
