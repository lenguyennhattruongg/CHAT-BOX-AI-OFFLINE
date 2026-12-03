// model_manager.h - Quét thư mục model .gguf và hỗ trợ đổi model động
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ModelInfo {
    std::string name;        // tên file (ví dụ Llama-3.2-3B-Instruct-Q4_K_M.gguf)
    std::string path;        // đường dẫn đầy đủ (UTF-8)
    uint64_t    size_bytes = 0;
};

// Xác định thư mục chứa model (lấy thư mục cha của model đang chạy, fallback C:\models).
std::string detect_models_dir(const std::string & current_model_path);

// Quét tất cả file .gguf trong thư mục `models_dir`, sắp xếp theo tên.
std::vector<ModelInfo> scan_models(const std::string & models_dir);

// Định dạng kích thước file gọn dễ đọc (GB / MB).
std::string format_file_size(uint64_t bytes);
