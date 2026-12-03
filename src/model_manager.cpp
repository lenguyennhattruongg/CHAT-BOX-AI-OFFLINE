// model_manager.cpp - Cài đặt quét và định dạng danh sách model GGUF
#include "model_manager.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

static bool ends_with_gguf(const std::string & name) {
    if (name.size() < 5) {
        return false;
    }
    std::string ext = name.substr(name.size() - 5);
    for (char & ch : ext) {
        ch = (char) std::tolower((unsigned char) ch);
    }
    return ext == ".gguf";
}

std::string detect_models_dir(const std::string & current_model_path) {
    std::error_code ec;
    if (!current_model_path.empty()) {
        const fs::path parent = fs::u8path(current_model_path).parent_path();
        if (!parent.empty() && fs::exists(parent, ec) && fs::is_directory(parent, ec)) {
            return parent.u8string();
        }
    }
    if (fs::exists(fs::u8path("C:\\models"), ec)) {
        return "C:\\models";
    }
    return "models";
}

std::vector<ModelInfo> scan_models(const std::string & models_dir) {
    std::vector<ModelInfo> list;
    std::error_code        ec;
    const fs::path         dir = fs::u8path(models_dir);
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return list;
    }

    for (const auto & entry : fs::directory_iterator(dir, ec)) {
        if (ec || !entry.is_regular_file(ec)) {
            continue;
        }
        const std::string name = entry.path().filename().u8string();
        if (!ends_with_gguf(name)) {
            continue;
        }
        ModelInfo info;
        info.name       = name;
        info.path       = entry.path().u8string();
        info.size_bytes = entry.file_size(ec);
        list.push_back(std::move(info));
    }

    std::sort(list.begin(), list.end(), [](const ModelInfo & a, const ModelInfo & b) {
        return a.name < b.name;
    });
    return list;
}

std::string format_file_size(uint64_t bytes) {
    char buf[32];
    const double gb = (double) bytes / (1024.0 * 1024.0 * 1024.0);
    if (gb >= 1.0) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", gb);
    } else {
        const double mb = (double) bytes / (1024.0 * 1024.0);
        std::snprintf(buf, sizeof(buf), "%.0f MB", mb);
    }
    return std::string(buf);
}
