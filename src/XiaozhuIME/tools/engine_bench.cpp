// 隔离用户目录里的引擎耗时。不打开正在使用的 %AppData%\Rime。
// engine_bench.exe <rime.dll> <共享数据> <用户目录> <日志> <标签>
#include "rime_api.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

namespace {
int ElapsedUs(std::chrono::steady_clock::time_point start) {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - start)
                                .count());
}

void WriteStats(std::ofstream& out, const std::string& name, std::vector<int> values) {
    out << name << "_n=" << values.size() << "\n";
    if (values.empty()) return;
    std::sort(values.begin(), values.end());
    auto at = [&](double ratio) {
        size_t index = static_cast<size_t>(std::ceil(ratio * values.size())) - 1;
        if (index >= values.size()) index = values.size() - 1;
        return values[index];
    };
    out << name << "_p50_us=" << values[(values.size() - 1) / 2] << "\n";
    out << name << "_p95_us=" << at(0.95) << "\n";
    out << name << "_p99_us=" << at(0.99) << "\n";
    out << name << "_max_us=" << values.back() << "\n";
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 6) return 2;
    std::ofstream out(argv[4]);
    SetDllDirectoryW(argv[1]);
    std::wstring dll_dir = argv[1];
    auto slash = dll_dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) SetDllDirectoryW(dll_dir.substr(0, slash).c_str());
    HMODULE module = LoadLibraryW(argv[1]);
    if (!module) {
        out << "load_fail=" << GetLastError() << "\n";
        return 1;
    }
    auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(module, "rime_get_api"));
    RimeApi* api = get_api();
    char label[128]{};
    WideCharToMultiByte(CP_UTF8, 0, argv[5], -1, label, 128, nullptr, nullptr);
    out << "label=" << label << "\n";
    if (api->get_version()) out << "rime_version=" << api->get_version() << "\n";
    char shared[MAX_PATH]{};
    char user[MAX_PATH]{};
    WideCharToMultiByte(CP_UTF8, 0, argv[2], -1, shared, MAX_PATH, nullptr, nullptr);
    WideCharToMultiByte(CP_UTF8, 0, argv[3], -1, user, MAX_PATH, nullptr, nullptr);
    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = shared;
    traits.user_data_dir = user;
    traits.distribution_name = "Weasel";
    traits.distribution_version = "0.17.4";
    traits.app_name = "rime.xiaozhu-engine-bench";
    traits.min_log_level = 2;
    traits.log_dir = "";
    auto wall = std::chrono::steady_clock::now();
    api->setup(&traits);
    api->initialize(&traits);
    out << "initialize_ms=" << (ElapsedUs(wall) / 1000) << "\n";
    wall = std::chrono::steady_clock::now();
    Bool started = api->start_maintenance(True);
    api->join_maintenance_thread();
    out << "maintenance_return=" << (started ? 1 : 0) << "\n";
    out << "maintenance_ms=" << (ElapsedUs(wall) / 1000) << "\n";
    wall = std::chrono::steady_clock::now();
    RimeSessionId session = api->create_session();
    Bool selected = session && api->select_schema(session, "rime_ice");
    out << "session_ms=" << (ElapsedUs(wall) / 1000) << "\n";
    out << "schema_ok=" << (selected ? 1 : 0) << "\n";
    if (!selected) {
        api->finalize();
        return 1;
    }
    const char* word = "nihao";
    std::vector<int> keys;
    std::vector<int> contexts;
    for (int i = 0; i < 100; ++i) {
        api->process_key(session, 0xff1b, 0);
        for (const char* cursor = word; *cursor; ++cursor) {
            auto t0 = std::chrono::steady_clock::now();
            api->process_key(session, static_cast<unsigned char>(*cursor), 0);
            int key_us = ElapsedUs(t0);
            RIME_STRUCT(RimeContext, context);
            auto t1 = std::chrono::steady_clock::now();
            api->get_context(session, &context);
            int context_us = ElapsedUs(t1);
            api->free_context(&context);
            keys.push_back(key_us);
            contexts.push_back(context_us);
        }
    }
    WriteStats(out, "engine_key", keys);
    WriteStats(out, "engine_context", contexts);
    api->process_key(session, 0xff1b, 0);
    for (const char* cursor = "yi"; *cursor; ++cursor) api->process_key(session, static_cast<unsigned char>(*cursor), 0);
    std::vector<int> pages;
    for (int i = 0; i < 50; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        api->process_key(session, (i % 2) ? 0xff55 : 0xff56, 0);
        pages.push_back(ElapsedUs(t0));
    }
    WriteStats(out, "engine_page", pages);
    api->destroy_session(session);
    api->finalize();
    FreeLibrary(module);
    out << "engine_done\n";
    return 0;
}
