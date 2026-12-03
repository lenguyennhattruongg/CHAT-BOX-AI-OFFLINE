// storage.h - Lưu, đọc, liệt kê và xóa lịch sử hội thoại dưới dạng file JSON
#pragma once
#include <cstddef>
#include <string>
#include <vector>
#include "engine.h"

struct SavedConversation {
    std::string id;                // tên file không gồm đuôi .json
    std::string file_path;         // đường dẫn đầy đủ (UTF-8)
    std::string created_at;        // thời điểm lưu
    std::string model_name;        // tên file model đã dùng
    size_t      message_count = 0; // tổng số tin nhắn trong hội thoại
};

// Lưu hội thoại ra file JSON trong `history_dir`. Nếu `custom_name` rỗng sẽ đặt theo ngày giờ.
bool save_conversation(
    const std::string & history_dir,
    const std::string & custom_name,
    const std::string & model_name,
    const std::vector<ChatMessage> & history,
    std::string & out_file,
    std::string & error);

// Liệt kê các cuộc hội thoại đã lưu trong `history_dir` (mới nhất đứng đầu).
std::vector<SavedConversation> list_conversations(const std::string & history_dir);

// Đọc cuộc hội thoại theo số thứ tự (1..N) hoặc theo tên/id vào `out_history`.
bool load_conversation(
    const std::string & history_dir,
    const std::string & id_or_index,
    std::vector<ChatMessage> & out_history,
    std::string & out_title,
    std::string & error);

// Xóa cuộc hội thoại theo số thứ tự (1..N) hoặc theo tên/id.
bool delete_conversation(
    const std::string & history_dir,
    const std::string & id_or_index,
    std::string & out_deleted_name,
    std::string & error);
