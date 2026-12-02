cmake_minimum_required(VERSION 3.10)
project(lvgl)

set(CMAKE_C_STANDARD 99)#C99 # lvgl officially support C99 and above
set(CMAKE_CXX_STANDARD 17)#C17
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#=======================
# Project Configuration
#=======================
if(CMAKE_C_COMPILER_TARGET MATCHES "arm-none-linux" OR CMAKE_SYSTEM_PROCESSOR MATCHES "arm")
    set(PROJECT_PATH_STR "/app")
else()
    set(PROJECT_PATH_STR "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
add_definitions(-DPROJECT_PATH="${PROJECT_PATH_STR}")

#=======================
# Strict Compiler Flags (for project src only, not lvgl)
#=======================
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set(STRICT_C_FLAGS -Wall -Wextra -Wpedantic)
    set(STRICT_C_FLAGS ${STRICT_C_FLAGS} -Werror=return-type -Werror=uninitialized -Werror=pointer-arith)
    set(STRICT_C_FLAGS ${STRICT_C_FLAGS} -Werror=format-security -Werror=format=2)
    set(STRICT_C_FLAGS ${STRICT_C_FLAGS} -Wstrict-prototypes -Wmissing-prototypes)
    set(STRICT_C_FLAGS ${STRICT_C_FLAGS} -Wshadow -Wundef)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        set(STRICT_C_FLAGS ${STRICT_C_FLAGS} -Wlogical-op)
    endif()
endif()

set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)

#=======================
# LVGL Configuration
#=======================
if(NOT DEFINED CONFIG)
	set(CONFIG "SDL")
endif()

if(CONFIG STREQUAL "SDL")
	set(LV_CONF_FILE "lv_conf_sdl.h")
	add_definitions(-DFB_RUN=0)
	find_package(SDL2)
	find_package(SDL2_image)
	include_directories(${SDL2_INCLUDE_DIRS} ${SDL2_IMAGE_INCLUDE_DIRS})
elseif(CONFIG STREQUAL "FB")
	set(LV_CONF_FILE "lv_conf_fb.h")
	add_definitions(-DFB_RUN=1)
else()
	message(FATAL_ERROR "Unknown CONFIG: ${CONFIG}")
endif()

# Set LVGL config path
if(CONFIG STREQUAL "SDL")
    set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/include/lv_conf_sdl.h" CACHE PATH "")
else()
    set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/include/lv_conf_fb.h" CACHE PATH "")
endif()

add_subdirectory(lvgl)
target_include_directories(lvgl PUBLIC ${PROJECT_SOURCE_DIR})

# Add include directories
include_directories(${PROJECT_SOURCE_DIR}/include)

# Source files
set(SOURCES
    src/core/ai_style_config.c
    src/core/font_manager.c
    src/core/key_manager.c
    src/core/page_manager.c
    src/core/sim_automation.c
    src/core/style_manager.c
    src/core/ui_common.c
    src/main/simulator/main_simulator.c
    src/main/simulator/mouse_cursor_icon.c
    src/main/simulator/uiapp_start.c
    src/mock/file_manager.c
    src/mock/file_manager.c
    src/mock/media_manager.c
    src/mock/message_manager.c
    src/mock/param_manager.c
    src/mock/power_manager.c
    src/mock/player_manager.c
    src/pages/page_ai_photo_settings.c
    src/pages/page_ai_recognition_preview.c
    src/pages/page_ai_photo.c
    src/pages/page_ai_style_preview.c
    src/pages/page_album.c
    src/pages/page_chat.c
    src/pages/page_home.c
    src/pages/page_photo_preview.c
    src/pages/page_photo_settings.c
    src/pages/page_photo.c
    src/pages/page_system_settings.c
    src/pages/page_test.c
    src/pages/page_key_test.c
    src/pages/page_touch_test.c
    src/pages/page_boot_switch_test.c
    src/pages/page_photo_resolution_test.c
    src/pages/page_loop_ptest.c
    src/pages/page_loop_vtest.c
    src/pages/page_loop_captest.c
    src/pages/page_screen_display_test.c
    src/pages/page_version_info.c
    src/pages/page_video_settings.c
    src/pages/page_video_album.c
    src/pages/page_video_preview.c
    src/pages/page_video.c
    src/pages/page_wifi_list.c
    src/ui/filter_panel.c
    src/ui/gesture_back.c
    src/ui/top_notice.c
    src/ui/volume_bar.c
    src/ui/brightness_bar.c
    src/ui/zoom_bar.c
    src/ui/status_bar.c
)

# Framebuffer manager (only for FB mode)
if(CONFIG STREQUAL "FB")
    list(APPEND SOURCES src/core/image_process_manager.c)
    list(APPEND SOURCES src/core/image_recognition_manager.c)
    list(APPEND SOURCES src/core/framebuffer_manager.c)
    list(APPEND SOURCES src/core/wifi_manager.c)
    list(APPEND SOURCES src/core/sound_manager.c)
    list(APPEND SOURCES src/core/chat_manager.c)
else()
    list(APPEND SOURCES src/mock/image_process_manager.c)
    list(APPEND SOURCES src/mock/image_recognition_manager.c)
    list(APPEND SOURCES src/mock/wifi_manager.c)
    list(APPEND SOURCES src/mock/sound_manager.c)
    list(APPEND SOURCES src/mock/chat_manager.c)
endif()

add_executable(main ${SOURCES})
if(STRICT_C_FLAGS)
    target_compile_options(main PRIVATE ${STRICT_C_FLAGS})
endif()

# target_link_libraries(main lvgl lvgl::examples lvgl::demos lvgl::thorvg ${SDL2_LIBRARIES} ${SDL2_IMAGE_LIBRARIES} ${Libdrm_LIBRARIES} m pthread)
target_link_libraries(main lvgl lvgl::examples lvgl::demos lvgl::thorvg m pthread)
if(CONFIG STREQUAL "SDL")
	target_link_libraries(main ${SDL2_LIBRARIES} ${SDL2_IMAGE_LIBRARIES})
endif()

# FreeType library for Chinese font support
set(FREETYPE_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/freetype2")
if(CMAKE_C_COMPILER_TARGET MATCHES "arm-none-linux" OR CMAKE_SYSTEM_PROCESSOR MATCHES "arm")
    set(FREETYPE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/lib/arm-none-linux-musleabihf/libfreetype.a")
else()
    set(FREETYPE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/lib/x86_64/libfreetype.a")
endif()
target_include_directories(main PRIVATE ${FREETYPE_INCLUDE})
target_include_directories(lvgl PRIVATE ${FREETYPE_INCLUDE})
target_link_libraries(main ${FREETYPE_LIB})

if(CONFIG STREQUAL "FB")
    set(AISDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../components/AIsdk")
    set(AISDK_IMG2IMG_INCLUDE "${AISDK_ROOT}/install/musl_arm32/include/img2img")
    set(AISDK_IMAGE_RECOGNIZE_INCLUDE "${AISDK_ROOT}/install/musl_arm32/include/image_recognize")
    set(AISDK_LIB_DIR "${AISDK_ROOT}/install/musl_arm32/lib")
    set(AISDK_IMG2IMG_SO "${AISDK_LIB_DIR}/libimg2img.so")
    set(AISDK_IMG2IMG_SO_VER "${AISDK_LIB_DIR}/libimg2img.so.1.0.0")
    set(AISDK_IMAGE_RECOGNIZE_SO "${AISDK_LIB_DIR}/libimage_recognize.so")
    set(AISDK_IMAGE_RECOGNIZE_SO_VER "${AISDK_LIB_DIR}/libimage_recognize.so.1.0.0")

    target_include_directories(main PRIVATE ${AISDK_IMG2IMG_INCLUDE} ${AISDK_IMAGE_RECOGNIZE_INCLUDE})
    target_link_directories(main PRIVATE ${AISDK_LIB_DIR})

    if(EXISTS "${AISDK_IMG2IMG_SO}" OR EXISTS "${AISDK_IMG2IMG_SO_VER}")
        target_link_libraries(main img2img)
    else()
        message(WARNING "AIsdk libimg2img.so not found in ${AISDK_LIB_DIR}; FB build may fail")
    endif()

    if(EXISTS "${AISDK_IMAGE_RECOGNIZE_SO}" OR EXISTS "${AISDK_IMAGE_RECOGNIZE_SO_VER}")
        target_link_libraries(main image_recognize)
    else()
        message(WARNING "AIsdk libimage_recognize.so not found in ${AISDK_LIB_DIR}; FB build may fail")
    endif()
endif()

add_custom_target (run COMMAND ${EXECUTABLE_OUTPUT_PATH}/main DEPENDS main)
