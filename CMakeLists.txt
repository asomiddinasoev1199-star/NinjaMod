cmake_minimum_required(VERSION 3.18.1)
project("MyMod")

add_subdirectory(dobby)

add_library(MyMod SHARED
    main.cpp
)

target_link_libraries(MyMod
    dobby
    log
)
