// storage.cpp - Cài đặt lưu/đọc/xóa lịch sử hội thoại dạng JSON thuần C++17
#include "storage.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

static std::string current_timestamp_pretty() {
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

static std::string current_timestamp_filename() {
    std::time_t now = std::time(nullptr);
    std::tm     tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "chat_%04d%02d%02d_%02d%02d%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    return std::string(buf);
}

static std::string sanitize_filename(const std::string & raw) {
    std::string out;
    for (unsigned char ch : raw) {
        if (ch < 0x20 || ch == '<' || ch == '>' || ch == ':' || ch == '"' ||
            ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*') {
            continue;
        }
        if (ch == ' ') {
            out.push_back('_');
        } else {
            out.push_back((char) ch);
        }
    }
    while (!out.empty() && (out.back() == '.' || out.back() == '_' || out.back() == ' ')) {
        out.pop_back();
    }
    while (!out.empty() && (out.front() == '.' || out.front() == '_')) {
        out.erase(out.begin());
    }
    if (out.empty()) {
        return current_timestamp_filename();
    }
    return out;
}

static std::string json_escape(const std::string & s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char hex[8];
                    std::snprintf(hex, sizeof(hex), "\\u%04x", (unsigned) c);
                    out += hex;
                } else {
                    out.push_back((char) c);
                }
                break;
        }
    }
    return out;
}

// ---------- Bộ đọc JSON gọn nhẹ cho định dạng lịch sử ----------
namespace {

void append_utf8(uint32_t cp, std::string & out) {
    if (cp <= 0x7F) {
        out.push_back((char) cp);
    } else if (cp <= 0x7FF) {
        out.push_back((char) (0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back((char) (0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back((char) (0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back((char) (0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char) (0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char) (0xF0 | ((cp >> 18) & 0x07)));
        out.push_back((char) (0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char) (0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char) (0x80 | (cp & 0x3F)));
    }
}

struct JsonCursor {
    const std::string & src;
    size_t              pos = 0;

    void skip_ws() {
        while (pos < src.size() && std::isspace((unsigned char) src[pos])) {
            ++pos;
        }
    }

    bool consume(char expected) {
        skip_ws();
        if (pos < src.size() && src[pos] == expected) {
            ++pos;
            return true;
        }
        return false;
    }

    bool parse_hex4(uint32_t & val) {
        if (pos + 4 > src.size()) {
            return false;
        }
        val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src[pos++];
            val <<= 4;
            if (c >= '0' && c <= '9') {
                val |= (uint32_t) (c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val |= (uint32_t) (c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                val |= (uint32_t) (c - 'A' + 10);
            } else {
                return false;
            }
        }
        return true;
    }

    bool parse_string(std::string & out) {
        skip_ws();
        if (pos >= src.size() || src[pos] != '"') {
            return false;
        }
        ++pos;
        out.clear();
        while (pos < src.size()) {
            char c = src[pos++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos >= src.size()) {
                return false;
            }
            char esc = src[pos++];
            switch (esc) {
                case '"':  out.push_back('"');  break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/');  break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parse_hex4(cp)) {
                        return false;
                    }
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos + 2 <= src.size() &&
                        src[pos] == '\\' && src[pos + 1] == 'u') {
                        pos += 2;
                        uint32_t low = 0;
                        if (!parse_hex4(low)) {
                            return false;
                        }
                        cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    }
                    append_utf8(cp, out);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool skip_value() {
        skip_ws();
        if (pos >= src.size()) {
            return false;
        }
        char c = src[pos];
        if (c == '"') {
            std::string dummy;
            return parse_string(dummy);
        }
        if (c == '{') {
            ++pos;
            if (consume('}')) {
                return true;
            }
            while (true) {
                std::string k;
                if (!parse_string(k) || !consume(':') || !skip_value()) {
                    return false;
                }
                if (consume('}')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
            }
        }
        if (c == '[') {
            ++pos;
            if (consume(']')) {
                return true;
            }
            while (true) {
                if (!skip_value()) {
                    return false;
                }
                if (consume(']')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
            }
        }
        while (pos < src.size()) {
            char d = src[pos];
            if (d == ',' || d == '}' || d == ']' || std::isspace((unsigned char) d)) {
                return true;
            }
            ++pos;
        }
        return true;
    }
};

struct ConversationFileData {
    std::string              created_at;
    std::string              model_name;
    std::vector<ChatMessage> messages;
};

bool parse_message_object(JsonCursor & cur, ChatMessage & msg) {
    if (!cur.consume('{')) {
        return false;
    }
    if (cur.consume('}')) {
        return true;
    }
    while (true) {
        std::string key;
        if (!cur.parse_string(key) || !cur.consume(':')) {
            return false;
        }
        if (key == "role") {
            if (!cur.parse_string(msg.role)) {
                return false;
            }
        } else if (key == "content") {
            if (!cur.parse_string(msg.content)) {
                return false;
            }
        } else if (!cur.skip_value()) {
            return false;
        }
        if (cur.consume('}')) {
            return true;
        }
        if (!cur.consume(',')) {
            return false;
        }
    }
}

bool parse_conversation_json(const std::string & content, ConversationFileData & out) {
    JsonCursor cur{ content, 0 };
    if (!cur.consume('{')) {
        return false;
    }
    if (cur.consume('}')) {
        return false;
    }
    while (true) {
        std::string key;
        if (!cur.parse_string(key) || !cur.consume(':')) {
            return false;
        }
        if (key == "created_at") {
            if (!cur.parse_string(out.created_at)) {
                return false;
            }
        } else if (key == "model") {
            if (!cur.parse_string(out.model_name)) {
                return false;
            }
        } else if (key == "messages") {
            if (!cur.consume('[')) {
                return false;
            }
            if (!cur.consume(']')) {
                while (true) {
                    ChatMessage msg;
                    if (!parse_message_object(cur, msg)) {
                        return false;
                    }
                    if (!msg.role.empty()) {
                        out.messages.push_back(std::move(msg));
                    }
                    if (cur.consume(']')) {
                        break;
                    }
                    if (!cur.consume(',')) {
                        return false;
                    }
                }
            }
        } else if (!cur.skip_value()) {
            return false;
        }

        if (cur.consume('}')) {
            return true;
        }
        if (!cur.consume(',')) {
            return false;
        }
    }
}

bool read_file_utf8(const fs::path & path, std::string & out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out = oss.str();
    return true;
}

bool is_all_digits(const std::string & s) {
    if (s.empty()) {
        return false;
    }
    for (unsigned char c : s) {
        if (!std::isdigit(c)) {
            return false;
        }
    }
    return true;
}

bool resolve_conversation(
    const std::string & history_dir,
    const std::string & id_or_index,
    SavedConversation & out,
    std::string & error) {
    const auto list = list_conversations(history_dir);
    if (list.empty()) {
        error = "chưa có cuộc hội thoại nào được lưu trong " + history_dir;
        return false;
    }
    if (is_all_digits(id_or_index)) {
        try {
            const size_t idx = std::stoul(id_or_index);
            if (idx >= 1 && idx <= list.size()) {
                out = list[idx - 1];
                return true;
            }
        } catch (...) {
        }
    }
    for (const auto & item : list) {
        if (item.id == id_or_index || (item.id + ".json") == id_or_index) {
            out = item;
            return true;
        }
    }
    error = "không tìm thấy hội thoại '" + id_or_index + "' (gõ /lichsu để xem danh sách)";
    return false;
}

}  // namespace

bool save_conversation(
    const std::string & history_dir,
    const std::string & custom_name,
    const std::string & model_name,
    const std::vector<ChatMessage> & history,
    std::string & out_file,
    std::string & error) {
    if (history.size() <= 1) {
        error = "hội thoại chưa có tin nhắn nào để lưu";
        return false;
    }

    std::error_code ec;
    const fs::path  dir = fs::u8path(history_dir);
    fs::create_directories(dir, ec);
    if (ec) {
        error = "không tạo được thư mục " + history_dir;
        return false;
    }

    const std::string base_id   = sanitize_filename(custom_name);
    std::string       id        = base_id;
    fs::path          file_path = dir / fs::u8path(id + ".json");
    // Tránh ghi đè âm thầm nếu file trùng tên đã tồn tại
    for (int suffix = 1; fs::exists(file_path, ec); ++suffix) {
        id        = base_id + "_" + std::to_string(suffix);
        file_path = dir / fs::u8path(id + ".json");
    }
    const std::string timestamp = current_timestamp_pretty();

    std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        error = "không mở được file để ghi: " + file_path.u8string();
        return false;
    }

    const std::string short_model = fs::u8path(model_name).filename().u8string();
    ofs << "{\n";
    ofs << "  \"id\": \"" << json_escape(id) << "\",\n";
    ofs << "  \"created_at\": \"" << json_escape(timestamp) << "\",\n";
    ofs << "  \"model\": \"" << json_escape(short_model) << "\",\n";
    ofs << "  \"messages\": [\n";
    for (size_t i = 0; i < history.size(); ++i) {
        ofs << "    {\"role\": \"" << json_escape(history[i].role)
            << "\", \"content\": \"" << json_escape(history[i].content) << "\"}";
        if (i + 1 < history.size()) {
            ofs << ",";
        }
        ofs << "\n";
    }
    ofs << "  ]\n";
    ofs << "}\n";
    ofs.close();

    if (!ofs) {
        error = "lỗi khi ghi dữ liệu ra file JSON";
        return false;
    }

    out_file = file_path.u8string();
    return true;
}

std::vector<SavedConversation> list_conversations(const std::string & history_dir) {
    std::vector<SavedConversation> items;
    std::error_code                ec;
    const fs::path                 dir = fs::u8path(history_dir);
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        return items;
    }

    for (const auto & entry : fs::directory_iterator(dir, ec)) {
        if (ec || !entry.is_regular_file(ec)) {
            continue;
        }
        if (entry.path().extension() != ".json") {
            continue;
        }
        std::string text;
        if (!read_file_utf8(entry.path(), text)) {
            continue;
        }
        ConversationFileData data;
        if (!parse_conversation_json(text, data)) {
            continue;
        }
        SavedConversation sc;
        sc.id            = entry.path().stem().u8string();
        sc.file_path     = entry.path().u8string();
        sc.created_at    = data.created_at;
        sc.model_name    = data.model_name;
        sc.message_count = data.messages.size();
        items.push_back(std::move(sc));
    }

    std::sort(items.begin(), items.end(), [](const SavedConversation & a, const SavedConversation & b) {
        if (a.created_at != b.created_at) {
            return a.created_at > b.created_at;
        }
        return a.id > b.id;
    });
    return items;
}

bool load_conversation(
    const std::string & history_dir,
    const std::string & id_or_index,
    std::vector<ChatMessage> & out_history,
    std::string & out_title,
    std::string & error) {
    SavedConversation target;
    if (!resolve_conversation(history_dir, id_or_index, target, error)) {
        return false;
    }

    std::string text;
    if (!read_file_utf8(fs::u8path(target.file_path), text)) {
        error = "không đọc được file: " + target.file_path;
        return false;
    }

    ConversationFileData data;
    if (!parse_conversation_json(text, data) || data.messages.empty()) {
        error = "file lịch sử không hợp lệ hoặc trống: " + target.id;
        return false;
    }

    out_history = std::move(data.messages);
    out_title   = target.id;
    return true;
}

bool delete_conversation(
    const std::string & history_dir,
    const std::string & id_or_index,
    std::string & out_deleted_name,
    std::string & error) {
    SavedConversation target;
    if (!resolve_conversation(history_dir, id_or_index, target, error)) {
        return false;
    }

    std::error_code ec;
    if (!fs::remove(fs::u8path(target.file_path), ec) || ec) {
        error = "không xóa được file: " + target.file_path;
        return false;
    }
    out_deleted_name = target.id;
    return true;
}
