// metrics.h - Đo hiệu năng (tokens/s, TTFT latency, RAM, VRAM) và ghi log CSV
#pragma once
#include <string>
#include "engine.h"

struct MemoryUsage {
    double ram_mb        = -1.0;  // RAM tiến trình đang sử dụng (MB)
    double vram_used_mb  = -1.0;  // VRAM GPU NVIDIA đang dùng (MB), -1 nếu không có NVML
    double vram_total_mb = -1.0;  // Tổng VRAM GPU NVIDIA (MB), -1 nếu không có NVML
};

struct TurnMetrics {
    double      prefill_tps = 0.0;
    double      decode_tps  = 0.0;
    double      ttft_ms     = 0.0;
    double      prefill_ms  = 0.0;
    double      decode_ms   = 0.0;
    double      total_ms    = 0.0;
    int         n_prompt    = 0;
    int         n_reused    = 0;
    int         n_generated = 0;
    int         ctx_used    = 0;
    int         ctx_total   = 0;
    MemoryUsage mem;
};

// Lấy mức tiêu thụ RAM của tiến trình và VRAM GPU NVIDIA (nếu máy có nvml.dll).
MemoryUsage query_memory_usage();

// Tính toán toàn bộ chỉ số hiệu năng cho một lượt chat.
TurnMetrics compute_turn_metrics(const ChatResult & r, int ctx_used, int ctx_total);

// In 1 dòng thống kê gọn bên dưới câu trả lời.
void print_turn_metrics(const TurnMetrics & m);

// Ghi thêm 1 dòng số liệu vào file CSV phục vụ chạy benchmark / viết báo cáo.
bool append_benchmark_csv(
    const std::string & csv_path,
    const EngineConfig & cfg,
    const TurnMetrics & m);
