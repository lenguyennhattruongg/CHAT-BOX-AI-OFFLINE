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
# Chương trình của nhóm. Khi thêm file .cpp mới thì thêm vào danh sách này.
add_executable(chatbot
    src/main.cpp
    src/engine.cpp
)
target_link_libraries(chatbot PRIVATE llama)
# Mã nguồn có tiếng Việt có dấu nên phải biên dịch theo UTF-8 (nếu không MSVC sẽ hiểu sai)
if (MSVC)
    target_compile_options(chatbot PRIVATE /utf-8)
endif()
# Đưa chatbot.exe vào build/bin/<Cấu hình>, cùng thư mục với các file .dll của llama.cpp
set_target_properties(chatbot PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
