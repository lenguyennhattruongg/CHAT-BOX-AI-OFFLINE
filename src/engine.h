// engine.h - LÕI CỦA CHATBOT (phần của người A)
//
// Engine bọc llama.cpp lại thành một lớp đơn giản để các phần khác dùng:
//   - load()   : nạp model GGUF, tạo context và sampler
//   - chat()   : nhận toàn bộ lịch sử hội thoại, sinh câu trả lời, gọi callback cho từng mảnh chữ (streaming)
//   - unload() : giải phóng model (dùng khi đổi sang model khác)
//
// Các phần khác (lịch sử, quản lý context, đo hiệu năng, chọn model) chỉ cần làm việc với
// std::vector<ChatMessage> và các hàm công khai bên dưới, không cần đụng vào llama.h.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "llama.h"
struct ChatMessage {
    std::string role;     // "system", "user" hoặc "assistant"
    std::string content;  // nội dung, luôn là UTF-8
};
struct EngineConfig {
    std::string model_path;       // đường dẫn tới file .gguf
    int   n_ctx        = 2048;    // độ dài ngữ cảnh (số token tối đa của cả hội thoại)
    int   n_gpu_layers = 0;       // 0 = chạy hoàn toàn bằng CPU
    int   n_threads    = 0;       // 0 = để llama.cpp tự chọn
    float temperature  = 0.8f;    // càng cao càng "sáng tạo"
    float min_p        = 0.05f;
};
// Kết quả của một lần chat()
struct ChatResult {
    bool        ok = false;
    std::string error;                 // lý do lỗi nếu ok == false
    std::string text;                  // toàn bộ câu trả lời
    bool        hit_context_limit = false;  // true nếu hết ngữ cảnh nên câu trả lời bị cắt hoặc không chạy được
    int         n_prompt_tokens    = 0;     // tổng số token của prompt (toàn bộ lịch sử)
    int         n_reused_tokens    = 0;     // số token được dùng lại từ bộ nhớ đệm (không phải tính lại)
    int         n_generated_tokens = 0;     // số token đã sinh ra
};
// Được gọi mỗi khi có thêm một mảnh chữ. Mảnh luôn là UTF-8 hoàn chỉnh (không bị cắt giữa ký tự).
using TokenCallback = std::function<void(const std::string &)>;
class Engine {
public:
    Engine() = default;
    ~Engine();
    Engine(const Engine &)             = delete;
    Engine & operator=(const Engine &) = delete;
    // Nạp model. Trả về false và ghi lý do vào *error nếu thất bại.
    // Lưu ý: gọi llama_backend_init() một lần ở đầu chương trình trước khi gọi load().
    bool load(const EngineConfig & cfg, std::string * error = nullptr);
    void unload();
    bool is_loaded() const { return model_ != nullptr; }
    // Sinh câu trả lời cho hội thoại `messages` (tin nhắn cuối cùng thường là của "user").
    // Engine tự tái sử dụng bộ nhớ đệm: nếu phần đầu của hội thoại không đổi so với lần trước thì không tính lại.
    // Nhờ vậy người viết phần lịch sử/context có thể thoải mái sửa, cắt bớt `messages` mà không cần biết bộ nhớ đệm.
    ChatResult chat(const std::vector<ChatMessage> & messages, const TokenCallback & on_piece);
    // Xóa bộ nhớ đệm (không bắt buộc, chỉ để giải phóng khi bắt đầu hội thoại mới)
    void reset_cache();
    // --- Các hàm hỗ trợ cho phần quản lý context / đo hiệu năng ---
    int n_ctx() const;                       // tổng độ dài ngữ cảnh
    int n_ctx_used() const { return (int) cache_tokens_.size(); }   // số token đang nằm trong bộ nhớ đệm
    // Đếm số token của một hội thoại sau khi áp mẫu chat. Trả về -1 nếu lỗi.
    int count_tokens(const std::vector<ChatMessage> & messages, bool add_assistant_prompt = true) const;
private:
    bool apply_template(const std::vector<ChatMessage> & messages, bool add_ass, std::string & out) const;
    bool tokenize(const std::string & text, bool add_special, std::vector<llama_token> & out) const;
    bool decode_tokens(const llama_token * tokens, int n, int pos0);
    llama_model *        model_ = nullptr;
    const llama_vocab *  vocab_ = nullptr;
    llama_context *      ctx_   = nullptr;
    llama_sampler *      smpl_  = nullptr;
    llama_batch_ext *    batch_ = nullptr;
    const char *         tmpl_  = nullptr;   // mẫu chat nằm trong file model
    std::vector<llama_token> cache_tokens_;  // các token hiện đang có trong bộ nhớ của context
};
