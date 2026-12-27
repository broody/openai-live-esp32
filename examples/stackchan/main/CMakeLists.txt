idf_component_register(SRCS "XiaoZhi.cpp" "main.cpp" "Face.cpp" "Power.cpp" "AppSupport.cpp" "Lights.cpp" "../../m5stack/main/Audio.cpp" "../../m5stack/main/Camera.cpp" "Motion.cpp" "../../common/StandaloneWifi.cpp" "../../m5stack/main/View.cpp"
    "../../common/fonts/live_font_16.c" "../../common/fonts/live_font_18.c"
    "../../common/fonts/live_font_22.c"
    INCLUDE_DIRS "." "../../m5stack/main" "../../common" "../../common/fonts"
    PRIV_INCLUDE_DIRS "$ENV{LIVE_VOICE_PRIVATE_DIR}"
    REQUIRES live_esp32 tcp_transport mbedtls esp_audio_codec json esp_driver_i2c m5stack_core_s3 esp_video esp_new_jpeg esp_wifi esp_event esp_netif
        nvs_flash esp_driver_uart esp_driver_usb_serial_jtag esp_app_format)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

# Neither a guardian nor an alternate provider is required for voice chat.
if(STACKCHAN_GUARDIAN_DIR)
    include("${STACKCHAN_GUARDIAN_DIR}/guardian.cmake")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE STACKCHAN_GUARDIAN=1)
    target_include_directories(${COMPONENT_LIB} PRIVATE "${STACKCHAN_GUARDIAN_DIR}")
endif()
if(STACKCHAN_XIAOZHI STREQUAL "device" OR STACKCHAN_XIAOZHI STREQUAL "header")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE STACKCHAN_DUAL=1)
    if(STACKCHAN_XIAOZHI STREQUAL "device")
        target_compile_definitions(${COMPONENT_LIB} PRIVATE STACKCHAN_XIAOZHI_NVS=1)
    elseif(NOT EXISTS "$ENV{LIVE_VOICE_PRIVATE_DIR}/xiaozhi_config.h")
        message(FATAL_ERROR "Header mode requires a private xiaozhi_config.h")
    endif()
elseif(DEFINED STACKCHAN_XIAOZHI AND NOT STACKCHAN_XIAOZHI STREQUAL "off")
    message(FATAL_ERROR "STACKCHAN_XIAOZHI must be off, header or device")
endif()
set(cjk_size 24)
set(cjk_bits 2)
include("../../common/fonts/Cjk.cmake")

# Limit the face and speaker meter to the standard StackChan example.
target_compile_definitions(${COMPONENT_LIB} PRIVATE STACKCHAN_FACE=1)
find_program(face_cxx NAMES c++ g++ clang++ REQUIRED NO_CMAKE_FIND_ROOT_PATH)
set(face_compiler "${CMAKE_CURRENT_BINARY_DIR}/render_face")
set(face_assets "${CMAKE_CURRENT_BINARY_DIR}/robot_face.bin")
add_custom_command(OUTPUT "${face_assets}"
    COMMAND "${face_cxx}" -std=c++17 -O2 "${CMAKE_CURRENT_SOURCE_DIR}/FaceArt.cpp" -o "${face_compiler}"
    COMMAND "${face_compiler}" "${face_assets}.tmp"
    COMMAND "${CMAKE_COMMAND}" -E rename "${face_assets}.tmp" "${face_assets}"
    DEPENDS FaceArt.cpp FaceAtlas.hpp
    VERBATIM)
target_add_binary_data(${COMPONENT_LIB} "${face_assets}" BINARY)
