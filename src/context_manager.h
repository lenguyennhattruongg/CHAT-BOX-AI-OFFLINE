// context_manager.h - Quản lý ngữ cảnh tự động (Sliding Window)
#pragma once
#include <vector>
#include "engine.h"

struct TrimResult {
    int  removed_messages = 0;  // số tin nhắn cũ đã cắt bớt
    int  prompt_tokens    = 0;  // số token sau khi cắt
    int  n_ctx            = 0;  // tổng dung lượng ngữ cảnh
    bool error            = false;
};

// Kiểm tra số token của hội thoại bằng engine.count_tokens().
// Nếu vượt ngưỡng (mặc định 85% n_ctx hoặc chừa ít nhất reserve_answer_tokens cho câu trả lời),
// tự động xóa các cặp user/assistant cũ nhất và luôn giữ lại history[0] (system) + tin nhắn cuối.
TrimResult ensure_context_budget(
    const Engine & engine,
    std::vector<ChatMessage> & history,
    double warn_ratio = 0.85,
    int reserve_answer_tokens = 256);
