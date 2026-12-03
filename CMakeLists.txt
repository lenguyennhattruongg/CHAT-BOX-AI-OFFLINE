cmake_minimum_required(VERSION 3.15)
project(OfflineChatbot CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Tắt các phần không cần của llama.cpp cho build nhanh hơn
set(LLAMA_CURL OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)

# Nhúng llama.cpp vào project
add_subdirectory(third_party/llama.cpp)

# Chương trình đầy đủ Đề 46 (Engine + 4 module chức năng)
add_executable(chatbot
    src/main.cpp
    src/engine.cpp
    src/context_manager.cpp
    src/storage.cpp
    src/model_manager.cpp
    src/metrics.cpp
)
target_link_libraries(chatbot PRIVATE llama)

# Thư viện Win32 cho đo RAM (GetProcessMemoryInfo) và đọc tham số CLI UTF-8
if (WIN32)
    target_link_libraries(chatbot PRIVATE psapi shell32)
endif()

# Mã nguồn có tiếng Việt có dấu nên phải biên dịch theo UTF-8
if (MSVC)
    target_compile_options(chatbot PRIVATE /utf-8)
endif()

# Đưa chatbot.exe vào build/bin/<Cấu hình>, cùng thư mục với các file .dll
set_target_properties(chatbot PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
