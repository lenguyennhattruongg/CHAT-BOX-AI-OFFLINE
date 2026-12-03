// metrics.cpp - Cài đặt đo RAM (Win32 PSAPI), VRAM (NVML động), tokens/s và xuất CSV
#include "metrics.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#    include <psapi.h>
#endif

namespace fs = std::filesystem;

#ifdef _WIN32
namespace {

struct NvmlMemory {
    unsigned long long total;
    unsigned long long free;
    unsigned long long used;
};

using NvmlInitFn        = int (*)();
using NvmlGetCountFn    = int (*)(unsigned int *);
using NvmlGetByIndexFn  = int (*)(unsigned int, void **);
using NvmlGetMemInfoFn  = int (*)(void *, NvmlMemory *);

struct NvmlLoader {
    bool             attempted = false;
    bool             ready     = false;
    HMODULE          dll       = nullptr;
    NvmlGetCountFn   get_count = nullptr;
    NvmlGetByIndexFn get_dev   = nullptr;
    NvmlGetMemInfoFn get_mem   = nullptr;

    void ensure_init() {
        if (attempted) {
            return;
        }
        attempted = true;
        dll       = LoadLibraryA("nvml.dll");
        if (!dll) {
            dll = LoadLibraryA("C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
        }
        if (!dll) {
            return;
        }
        auto init_fn = (NvmlInitFn) (void *) GetProcAddress(dll, "nvmlInit_v2");
        get_count    = (NvmlGetCountFn) (void *) GetProcAddress(dll, "nvmlDeviceGetCount_v2");
        get_dev      = (NvmlGetByIndexFn) (void *) GetProcAddress(dll, "nvmlDeviceGetHandleByIndex_v2");
        get_mem      = (NvmlGetMemInfoFn) (void *) GetProcAddress(dll, "nvmlDeviceGetMemoryInfo");
        if (!init_fn || !get_count || !get_dev || !get_mem) {
            return;
        }
        if (init_fn() == 0) {
            ready = true;
        }
    }
};

NvmlLoader & nvml() {
    static NvmlLoader loader;
    return loader;
}

}  // namespace
#endif

MemoryUsage query_memory_usage() {
    MemoryUsage u;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *) &pmc, sizeof(pmc))) {
        u.ram_mb = (double) pmc.WorkingSetSize / (1024.0 * 1024.0);
    }

    auto & nv = nvml();
    nv.ensure_init();
    if (nv.ready) {
        unsigned int count = 0;
        void *       dev   = nullptr;
        NvmlMemory   mem{};
        if (nv.get_count(&count) == 0 && count > 0 &&
            nv.get_dev(0, &dev) == 0 &&
            nv.get_mem(dev, &mem) == 0) {
            u.vram_used_mb  = (double) mem.used / (1024.0 * 1024.0);
            u.vram_total_mb = (double) mem.total / (1024.0 * 1024.0);
        }
    }
#endif
    return u;
}

TurnMetrics compute_turn_metrics(const ChatResult & r, int ctx_used, int ctx_total) {
    TurnMetrics m;
    m.ttft_ms     = r.ttft_ms;
    m.prefill_ms  = r.prefill_ms;
    m.decode_ms   = r.decode_ms;
    m.total_ms    = r.prefill_ms + r.decode_ms;
    m.n_prompt    = r.n_prompt_tokens;
    m.n_reused    = r.n_reused_tokens;
    m.n_generated = r.n_generated_tokens;
    m.ctx_used    = ctx_used;
    m.ctx_total   = ctx_total;

    const int n_new_prompt = std::max(0, r.n_prompt_tokens - r.n_reused_tokens);
    if (r.prefill_ms > 0.0 && n_new_prompt > 0) {
        m.prefill_tps = (double) n_new_prompt * 1000.0 / r.prefill_ms;
    }
    if (r.decode_ms > 0.0 && r.n_generated_tokens > 0) {
        m.decode_tps = (double) r.n_generated_tokens * 1000.0 / r.decode_ms;
    }
    m.mem = query_memory_usage();
    return m;
}

void print_turn_metrics(const TurnMetrics & m) {
    std::printf(
        "\033[90m[Hiệu năng] TTFT: %.0f ms | Tổng: %.2f s | Prefill: %.1f tok/s | Decode: %.1f tok/s (%d tok) | Ngữ cảnh: %d/%d",
        m.ttft_ms, m.total_ms / 1000.0, m.prefill_tps, m.decode_tps, m.n_generated, m.ctx_used, m.ctx_total);
    if (m.mem.ram_mb >= 0.0) {
        std::printf(" | RAM: %.0f MB", m.mem.ram_mb);
    }
    if (m.mem.vram_used_mb >= 0.0 && m.mem.vram_total_mb > 0.0) {
        std::printf(" | VRAM: %.0f/%.0f MB", m.mem.vram_used_mb, m.mem.vram_total_mb);
    }
    std::printf("\033[0m\n");
}

static std::string csv_escape(const std::string & s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) {
        return s;
    }
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') {
            out += "\"\"";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

static std::string now_iso_local() {
    std::time_t now = std::time(nullptr);
    std::tm     tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    return std::string(buf);
}

bool append_benchmark_csv(
    const std::string & csv_path,
    const EngineConfig & cfg,
    const TurnMetrics & m) {
    std::error_code ec;
    const fs::path  p = fs::u8path(csv_path);
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
    }

    const bool write_header = (!fs::exists(p, ec) || fs::file_size(p, ec) == 0);
    std::ofstream ofs(p, std::ios::binary | std::ios::app);
    if (!ofs) {
        return false;
    }

    if (write_header) {
        ofs << "timestamp,model,n_ctx,n_gpu_layers,n_threads,n_prompt,n_reused,n_generated,"
               "ttft_ms,prefill_ms,decode_ms,total_ms,prefill_tps,decode_tps,ram_mb,vram_used_mb,vram_total_mb\n";
    }

    const std::string model_name = fs::u8path(cfg.model_path).filename().u8string();
    char              line[512];
    std::snprintf(
        line, sizeof(line),
        "%s,%s,%d,%d,%d,%d,%d,%d,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%.1f,%.1f,%.1f\n",
        now_iso_local().c_str(),
        csv_escape(model_name).c_str(),
        cfg.n_ctx,
        cfg.n_gpu_layers,
        cfg.n_threads,
        m.n_prompt,
        m.n_reused,
        m.n_generated,
        m.ttft_ms,
        m.prefill_ms,
        m.decode_ms,
        m.total_ms,
        m.prefill_tps,
        m.decode_tps,
        m.mem.ram_mb,
        m.mem.vram_used_mb,
        m.mem.vram_total_mb);
    ofs << line;
    return static_cast<bool>(ofs);
}
