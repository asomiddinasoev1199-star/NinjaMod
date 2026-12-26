cmake_minimum_required(VERSION 3.18.1)
project("MyMod")

include_directories(hook)

add_library(MyMod SHARED
    main.cpp
    hook/And64InlineHook.cpp
)

target_link_libraries(MyMod
    log
)
