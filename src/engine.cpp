// engine.cpp - cài đặt lõi chatbot, xem engine.h để biết cách dùng
#include "engine.h"
#include <algorithm>
#include <chrono>
#include <cstdint>

// Số token tối đa đưa vào llama_process mỗi lần. Prompt dài hơn sẽ được chia nhỏ.
static const int kMaxChunk = 512;

// Trả về số byte đầu của chuỗi s tạo thành các ký tự UTF-8 hoàn chỉnh.
// Một token có thể chỉ chứa một phần ký tự (tiếng Việt có dấu hay bị vậy), nên phải giữ phần dở dang
// lại chờ token sau, nếu không console sẽ hiện ký tự lỗi.
static size_t utf8_complete_prefix(const std::string & s) {
    const size_t n = s.size();
    size_t i       = n;
    int    back    = 0;
    while (i > 0 && back < 4) {
        const unsigned char c = (unsigned char) s[i - 1];
        ++back;
        if ((c & 0xC0) != 0x80) {  // byte đầu của ký tự (hoặc ký tự ASCII)
            const int need = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
            return (back < need) ? (i - 1) : n;
        }
        --i;
    }
    return n;
}

Engine::~Engine() {
    unload();
}

bool Engine::load(const EngineConfig & cfg, std::string * error) {
    auto fail = [&](const std::string & msg) {
        if (error) {
            *error = msg;
        }
        unload();
        return false;
    };

    unload();

    if (cfg.n_ctx <= 0) {
        return fail("độ dài ngữ cảnh (-c) phải lớn hơn 0");
    }

    llama_model_params mparams = llama_model_default_params();
    mparams.n_gpu_layers       = cfg.n_gpu_layers;
    model_ = llama_model_load_from_file(cfg.model_path.c_str(), mparams);
    if (!model_) {
        return fail("không nạp được model: " + cfg.model_path);
    }

    vocab_ = llama_model_get_vocab(model_);
    tmpl_  = llama_model_chat_template(model_, /* name */ nullptr);
    if (!tmpl_ || tmpl_[0] == '\0') {
        // Dự phòng khi file GGUF không gắn metadata chat_template
        tmpl_              = "chatml";
        fallback_template_ = true;
    } else {
        fallback_template_ = false;
    }

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx                = cfg.n_ctx;
    cparams.n_batch              = std::min(cfg.n_ctx, kMaxChunk);
    if (cfg.n_threads > 0) {
        cparams.n_threads       = cfg.n_threads;
        cparams.n_threads_batch = cfg.n_threads;
    }

    ctx_ = llama_init_from_model(model_, cparams);
    if (!ctx_) {
        return fail("không tạo được context (thử giảm -c, ví dụ -c 1024)");
    }

    smpl_ = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_sampler_chain_add(smpl_, llama_sampler_init_min_p(cfg.min_p, 1));
    llama_sampler_chain_add(smpl_, llama_sampler_init_temp(cfg.temperature));
    llama_sampler_chain_add(smpl_, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

    batch_ = llama_batch_ext_init(ctx_);
    if (!batch_) {
        return fail("không tạo được batch");
    }

    cache_tokens_.clear();
    return true;
}

void Engine::unload() {
    if (batch_) {
        llama_batch_ext_free(batch_);
        batch_ = nullptr;
    }
    if (smpl_) {
        llama_sampler_free(smpl_);
        smpl_ = nullptr;
    }
    if (ctx_) {
        llama_free(ctx_);
        ctx_ = nullptr;
    }
    if (model_) {
        llama_model_free(model_);
        model_ = nullptr;
    }
    vocab_             = nullptr;
    tmpl_              = nullptr;
    fallback_template_ = false;
    cache_tokens_.clear();
}

int Engine::n_ctx() const {
    return ctx_ ? (int) llama_n_ctx(ctx_) : 0;
}

void Engine::reset_cache() {
    if (ctx_) {
        llama_memory_clear(llama_get_memory(ctx_), true);
    }
    cache_tokens_.clear();
}

// Biến danh sách tin nhắn thành một chuỗi prompt theo mẫu chat của model (mỗi model một kiểu).
bool Engine::apply_template(const std::vector<ChatMessage> & messages, bool add_ass, std::string & out) const {
    std::vector<llama_chat_message> msgs;
    msgs.reserve(messages.size());
    size_t total_chars = 0;
    for (const auto & m : messages) {
        msgs.push_back({ m.role.c_str(), m.content.c_str() });
        total_chars += m.role.size() + m.content.size();
    }
    std::vector<char> buf(2 * total_chars + 512);
    int32_t len = llama_chat_apply_template(tmpl_, msgs.data(), msgs.size(), add_ass, buf.data(), (int32_t) buf.size());
    if (len > (int32_t) buf.size()) {
        buf.resize((size_t) len);
        len = llama_chat_apply_template(tmpl_, msgs.data(), msgs.size(), add_ass, buf.data(), (int32_t) buf.size());
    }
    if (len < 0) {
        return false;
    }
    out.assign(buf.data(), (size_t) len);
    return true;
}

bool Engine::tokenize(const std::string & text, bool add_special, std::vector<llama_token> & out) const {
    const int32_t n = -llama_tokenize(vocab_, text.c_str(), (int32_t) text.size(), nullptr, 0, add_special, true);
    if (n <= 0) {
        return false;
    }
    out.resize((size_t) n);
    return llama_tokenize(vocab_, text.c_str(), (int32_t) text.size(), out.data(), (int32_t) out.size(), add_special, true) >= 0;
}

int Engine::count_tokens(const std::vector<ChatMessage> & messages, bool add_assistant_prompt) const {
    if (!is_loaded()) {
        return -1;
    }
    std::string prompt;
    if (!apply_template(messages, add_assistant_prompt, prompt)) {
        return -1;
    }
    std::vector<llama_token> tokens;
    if (!tokenize(prompt, true, tokens)) {
        return -1;
    }
    return (int) tokens.size();
}

// Đưa n token vào model, token đầu có vị trí pos0. Chỉ lấy kết quả (logits) ở token cuối cùng.
bool Engine::decode_tokens(const llama_token * tokens, int n, int pos0) {
    int done = 0;
    while (done < n) {
        const int chunk = std::min(n - done, kMaxChunk);
        llama_batch_ext_clear(batch_);
        for (int i = 0; i < chunk; ++i) {
            const int32_t idx = llama_batch_ext_add_token(batch_, 0, tokens[done + i]);
            if (idx < 0) {
                return false;
            }
            const llama_pos pos = pos0 + done + i;
            llama_batch_ext_set_pos(batch_, idx, &pos);
        }
        if (done + chunk == n) {
            llama_batch_ext_set_output_logits(batch_, chunk - 1, true);
        }
        if (llama_process(ctx_, LLAMA_PROCESS_TYPE_DECODE, batch_) != 0) {
            return false;
        }
        done += chunk;
    }
    return true;
}

ChatResult Engine::chat(
    const std::vector<ChatMessage> & messages,
    const TokenCallback & on_piece,
    const StopCallback & should_stop) {
    using Clock = std::chrono::steady_clock;

    ChatResult r;
    if (!is_loaded()) {
        r.error = "chưa nạp model";
        return r;
    }
    if (messages.empty()) {
        r.error = "hội thoại đang trống";
        return r;
    }

    // 1. Áp mẫu chat rồi đổi thành token
    std::string prompt;
    if (!apply_template(messages, /* add_ass */ true, prompt)) {
        r.error = "không áp được mẫu chat của model";
        return r;
    }
    std::vector<llama_token> tokens;
    if (!tokenize(prompt, /* add_special */ true, tokens)) {
        r.error = "không tách được token cho prompt";
        return r;
    }

    const int n_ctx_total = n_ctx();
    r.n_prompt_tokens     = (int) tokens.size();
    if ((int) tokens.size() >= n_ctx_total) {
        r.hit_context_limit = true;
        r.error             = "hội thoại quá dài so với ngữ cảnh (" + std::to_string(tokens.size()) + "/" +
                  std::to_string(n_ctx_total) + " token)";
        return r;
    }

    // 2. Tìm phần đầu giống hệt bộ nhớ đệm để khỏi phải tính lại
    size_t n_common = 0;
    while (n_common < tokens.size() && n_common < cache_tokens_.size() && tokens[n_common] == cache_tokens_[n_common]) {
        ++n_common;
    }
    if (n_common == tokens.size()) {
        --n_common;  // luôn phải đưa ít nhất 1 token vào model để có kết quả sinh tiếp
    }

    llama_memory_t mem = llama_get_memory(ctx_);
    if (n_common < cache_tokens_.size()) {
        if (llama_memory_seq_rm(mem, 0, (llama_pos) n_common, -1)) {
            cache_tokens_.resize(n_common);
        } else {
            llama_memory_clear(mem, true);
            cache_tokens_.clear();
            n_common = 0;
        }
    }
    r.n_reused_tokens = (int) n_common;

    // 3. Đưa phần prompt còn lại vào model và đo thời gian prefill
    const auto t_start = Clock::now();
    if (!decode_tokens(tokens.data() + n_common, (int) (tokens.size() - n_common), (int) n_common)) {
        reset_cache();
        r.error = "model báo lỗi khi xử lý prompt";
        return r;
    }
    cache_tokens_.insert(cache_tokens_.end(), tokens.begin() + (long) n_common, tokens.end());
    const auto t_prefill_done = Clock::now();
    r.prefill_ms              = std::chrono::duration<double, std::milli>(t_prefill_done - t_start).count();

    // 4. Sinh từng token một, đo TTFT + tốc độ decode và đưa ra ngay (streaming)
    std::string pending;  // byte UTF-8 chưa đủ thành ký tự hoàn chỉnh
    std::string piece;
    bool        recorded_ttft = false;
    while (true) {
        if (should_stop && should_stop()) {
            r.stopped_by_user = true;
            break;
        }
        const llama_token next = llama_sampler_sample(smpl_, ctx_, -1);
        if (!recorded_ttft) {
            r.ttft_ms     = std::chrono::duration<double, std::milli>(Clock::now() - t_start).count();
            recorded_ttft = true;
        }
        if (llama_vocab_is_eog(vocab_, next)) {
            break;  // model báo đã trả lời xong
        }
        piece.resize(256);
        // special = false để không in các thẻ đặc biệt nội bộ của model ra màn hình
        int32_t n = llama_token_to_piece(vocab_, next, &piece[0], (int32_t) piece.size(), 0, false);
        if (n < 0) {
            piece.resize((size_t) -n);
            n = llama_token_to_piece(vocab_, next, &piece[0], (int32_t) piece.size(), 0, false);
        }
        if (n < 0) {
            r.error = "không đổi được token thành chữ";
            break;
        }
        pending.append(piece.data(), (size_t) n);
        ++r.n_generated_tokens;

        const size_t cut = utf8_complete_prefix(pending);
        if (cut > 0) {
            const std::string out = pending.substr(0, cut);
            pending.erase(0, cut);
            r.text += out;
            if (on_piece) {
                on_piece(out);
            }
        }

        if ((int) cache_tokens_.size() + 1 >= n_ctx_total) {
            r.hit_context_limit = true;
            break;
        }
        if (should_stop && should_stop()) {
            r.stopped_by_user = true;
            break;
        }

        // Đưa token vừa sinh vào model để sinh token kế tiếp
        if (!decode_tokens(&next, 1, (int) cache_tokens_.size())) {
            reset_cache();  // giữ trạng thái cache_tokens_ đồng bộ với bộ nhớ thực của ctx_
            r.error = "model báo lỗi khi sinh token";
            break;
        }
        cache_tokens_.push_back(next);
    }

    if (!pending.empty()) {
        r.text += pending;
        if (on_piece) {
            on_piece(pending);
        }
    }
    r.decode_ms = std::chrono::duration<double, std::milli>(Clock::now() - t_prefill_done).count();
    r.ok        = r.error.empty();
    return r;
}
