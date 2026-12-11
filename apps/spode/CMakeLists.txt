add_executable(spode main.cpp)
target_link_libraries(spode PRIVATE spode_core spode_gpu SDL3::SDL3 spode_warnings)
