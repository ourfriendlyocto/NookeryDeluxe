/* pc_cf_files.cpp - Finds the files made from the City Folk disc. See pc_cf_files.h. */
#include "pc_cf_files.h"

#include "pc_cf_convert.hpp"
#include "pc_cf_files.hpp"
#include "pc_platform.h"

#include <atomic>

namespace acgc::cityfolk {

std::filesystem::path files_dir() {
    char path[1024];
    if (!pc_platform_user_path("city_folk", path, sizeof(path))) {
        return {};
    }
    return std::filesystem::path(reinterpret_cast<const char8_t*>(path));
}

} // namespace acgc::cityfolk

namespace {
std::atomic<int> sReady{ -1 };
}

extern "C" int pc_cf_files_ready(void) {
    int ready = sReady;
    if (ready < 0) {
        ready = acgc::cityfolk::is_ready(acgc::cityfolk::files_dir()) ? 1 : 0;
        sReady = ready;
    }
    return ready;
}

extern "C" void pc_cf_files_changed(void) {
    sReady = -1;
}

extern "C" FILE* pc_cf_open(const char* name) {
    if (!pc_cf_files_ready()) {
        return nullptr;
    }
    const auto path = acgc::cityfolk::files_dir() / name;
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}
