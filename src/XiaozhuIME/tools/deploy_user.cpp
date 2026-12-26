// 用小住目录里的官方 librime 重新部署当前用户的雾凇配置。
#include "rime_api.h"

#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

namespace {
std::wstring Utf16(const std::string& text) {
    if (text.empty()) return {};
    int chars = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(chars, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), chars);
    return out;
}

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(bytes, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), bytes, nullptr, nullptr);
    return out;
}

int Elapsed(std::chrono::steady_clock::time_point start) {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - start)
                                .count());
}
}  // namespace

int wmain() {
    std::wstring install = L"C:\\Program Files\\XiaozhuIME";
    wchar_t* appdata = _wgetenv(L"APPDATA");
    wchar_t* local = _wgetenv(L"LOCALAPPDATA");
    if (!appdata || !local) return 2;
    std::wstring user = std::wstring(appdata) + L"\\Rime";
    std::wstring log_dir = std::wstring(local) + L"\\XiaozhuIME\\logs";
    std::string shared = Utf8(install + L"\\data");
    std::string user_utf8 = Utf8(user);
    std::string log_utf8 = Utf8(log_dir);
    CreateDirectoryW((std::wstring(local) + L"\\XiaozhuIME").c_str(), nullptr);
    CreateDirectoryW(log_dir.c_str(), nullptr);
    std::ofstream out(log_dir + L"\\deploy-log.txt");
    SetDllDirectoryW(install.c_str());
    HMODULE module = LoadLibraryW((install + L"\\rime.dll").c_str());
    if (!module) {
        out << "load_fail=" << GetLastError() << "\n";
        return 1;
    }
    auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(module, "rime_get_api"));
    RimeApi* api = get_api();
    if (api->get_version()) out << "rime_version=" << api->get_version() << "\n";
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = shared.c_str();
    traits.user_data_dir = user_utf8.c_str();
    traits.distribution_name = "小狼毫";
    traits.distribution_code_name = "Weasel";
    traits.distribution_version = "0.17.4";
    traits.app_name = "rime.weasel";
    traits.min_log_level = 1;
    traits.log_dir = log_utf8.c_str();
    auto start = std::chrono::steady_clock::now();
    api->setup(&traits);
    api->initialize(&traits);
    out << "initialize_ms=" << Elapsed(start) << "\n";
    start = std::chrono::steady_clock::now();
    Bool started = api->start_maintenance(True);
    api->join_maintenance_thread();
    out << "maintenance_return=" << (started ? 1 : 0) << "\n";
    out << "maintenance_ms=" << Elapsed(start) << "\n";
    if (api->deploy_config_file) {
        auto config_start = std::chrono::steady_clock::now();
        Bool deployed = api->deploy_config_file("weasel.yaml", "config_version");
        out << "weasel_deploy=" << (deployed ? 1 : 0) << "\n";
        out << "weasel_deploy_ms=" << Elapsed(config_start) << "\n";
    }
    RimeConfig config{};
    Bool opened = api->config_open("weasel", &config);
    out << "weasel_config_open=" << (opened ? 1 : 0) << "\n";
    if (opened && api->config_get_cstring) {
        const char* scheme = api->config_get_cstring(&config, "style/color_scheme");
        const char* dark = api->config_get_cstring(&config, "style/color_scheme_dark");
        out << "color_scheme=" << (scheme ? scheme : "") << "\n";
        out << "color_scheme_dark=" << (dark ? dark : "") << "\n";
        api->config_close(&config);
    }
    api->finalize();
    FreeLibrary(module);
    out << "deploy_done\n";
    return 0;
}
