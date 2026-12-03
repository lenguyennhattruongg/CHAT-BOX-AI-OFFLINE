// context_manager.cpp - Cài đặt Sliding Window giữ system prompt và cắt tin nhắn cũ
#include "context_manager.h"
#include <algorithm>

TrimResult ensure_context_budget(
    const Engine & engine,
    std::vector<ChatMessage> & history,
    double warn_ratio,
    int reserve_answer_tokens) {
    TrimResult res;
    res.n_ctx = engine.n_ctx();
    if (!engine.is_loaded() || res.n_ctx <= 0 || history.empty()) {
        res.error = true;
        return res;
    }

    int limit = std::min((int) (res.n_ctx * warn_ratio), res.n_ctx - reserve_answer_tokens);
    if (limit < 64) {
        limit = std::max(1, res.n_ctx - 32);
    }

    int tokens = engine.count_tokens(history, true);
    if (tokens < 0) {
        res.error = true;
        return res;
    }

    // Chỉ xóa phần giữa: giữ history[0] (system) và history.back() (câu hỏi vừa nhập)
    const size_t min_keep = (history[0].role == "system") ? 2 : 1;
    while (tokens > limit && history.size() > min_keep) {
        const size_t start = (history[0].role == "system") ? 1 : 0;
        if (history.size() - start >= 3 &&
            history[start].role == "user" &&
            history[start + 1].role == "assistant") {
            history.erase(history.begin() + (long) start, history.begin() + (long) (start + 2));
            res.removed_messages += 2;
        } else {
            history.erase(history.begin() + (long) start);
            res.removed_messages += 1;
        }

        tokens = engine.count_tokens(history, true);
        if (tokens < 0) {
            res.error = true;
            return res;
        }
    }

    res.prompt_tokens = tokens;
    return res;
}
