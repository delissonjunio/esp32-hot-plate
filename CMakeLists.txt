cmake_minimum_required(VERSION 3.16)
project(hot_plate_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)

set(SIM_SOURCES
    src/sim/main.c
    src/sim/hal_sim.c
    src/sim/sdl_backend.c
    src/sim/thermal_model.c
    src/gfx.c
    src/pi_controller.c
    src/profile_runner.c
    src/safety_monitor.c
    src/sensor_manager.c
    src/ui/idle_screen.c
    src/ui/run_screen.c
    src/ui/config_menu.c
    src/ui/fault_screen.c
)

add_executable(hot_plate_sim ${SIM_SOURCES})

target_include_directories(hot_plate_sim PRIVATE
    src
    src/sim
    ${SDL2_INCLUDE_DIRS}
)

target_link_libraries(hot_plate_sim PRIVATE
    ${SDL2_LIBRARIES}
    m
)

target_compile_options(hot_plate_sim PRIVATE -Wall -Wextra -Wno-unused-parameter)
