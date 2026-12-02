  cmake_minimum_required(VERSION 3.16)

  project(MicroPubSub LANGUAGES C)

  set(CMAKE_C_STANDARD 11)
  set(CMAKE_C_STANDARD_REQUIRED ON)
  set(CMAKE_C_EXTENSIONS OFF)

  enable_testing()

  add_library(mps_crc16 STATIC
      src/mps_crc16.c
  )

  target_include_directories(mps_crc16 PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_crc16 PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_smoke
      tests/test_smoke.c
  )
 
  target_compile_options(test_smoke PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME smoke
      COMMAND test_smoke
  )

  add_executable(test_crc16
      tests/test_crc16.c
  )

  target_link_libraries(test_crc16 PRIVATE
      mps_crc16
  )

  target_compile_options(test_crc16 PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME crc16
      COMMAND test_crc16
  )

  add_library(mps_crc32 STATIC
      src/mps_crc32.c
  )

  target_include_directories(mps_crc32 PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_crc32 PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_crc32
      tests/test_crc32.c
  )

  target_link_libraries(test_crc32 PRIVATE
      mps_crc32
  )

  target_compile_options(test_crc32 PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME crc32
      COMMAND test_crc32
  )

  add_library(mps_image STATIC
      src/mps_image.c
  )

  target_include_directories(mps_image PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_image PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_library(mps_boot_record STATIC
      src/mps_boot_record.c
  )

  target_include_directories(mps_boot_record PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mps_boot_record PUBLIC
      mps_crc32
      mps_image
  )

  target_compile_options(mps_boot_record PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_boot_record
      tests/test_boot_record.c
  )

  target_link_libraries(test_boot_record PRIVATE
      mps_boot_record
  )

  target_compile_options(test_boot_record PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  foreach(case wire_format round_trip arguments commit_marker corruption format_and_state image_ranges)
      add_test(NAME boot_record_${case} COMMAND test_boot_record ${case})
  endforeach()

  add_library(mps_ota STATIC
      src/mps_ota.c
  )

  target_include_directories(mps_ota PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_ota PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_library(mps_message_pool STATIC
      src/mps_message_pool.c
  )

  target_include_directories(mps_message_pool PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_message_pool PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_message_pool
      tests/test_message_pool.c
  )

  target_link_libraries(test_message_pool PRIVATE
      mps_message_pool
  )

  target_compile_options(test_message_pool PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME message_pool
      COMMAND test_message_pool
  )

  add_library(mps_frame STATIC
      src/mps_frame.c
  )

  target_include_directories(mps_frame PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mps_frame PUBLIC
      mps_crc16
      mps_message_pool
  )

  target_compile_options(mps_frame PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_frame
      tests/test_frame.c
  )

  target_link_libraries(test_frame PRIVATE
      mps_frame
  )

  target_compile_options(test_frame PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME frame
      COMMAND test_frame
  )

  add_library(mps_link_header STATIC
      src/mps_link_header.c
  )

  target_include_directories(mps_link_header PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mps_link_header PUBLIC
      mps_crc16
  )

  target_compile_options(mps_link_header PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_link_header
      tests/test_link_header.c
  )

  target_link_libraries(test_link_header PRIVATE
      mps_link_header
  )

  target_compile_options(test_link_header PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME link_header
      COMMAND test_link_header
  )

  add_library(mps_sequence STATIC
      src/mps_sequence.c
  )

  target_include_directories(mps_sequence PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_sequence PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_sequence
      tests/test_sequence.c
  )

  target_link_libraries(test_sequence PRIVATE
      mps_sequence
  )

  target_compile_options(test_sequence PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME sequence
      COMMAND test_sequence
  )

  add_library(mps_topic STATIC
      src/mps_topic.c
  )

  target_include_directories(mps_topic PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_topic PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_topic
      tests/test_topic.c
  )

  target_link_libraries(test_topic PRIVATE
      mps_topic
  )

  target_compile_options(test_topic PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME topic
      COMMAND test_topic
  )

  add_library(mps_queue STATIC
      src/mps_queue.c
  )

  target_include_directories(mps_queue PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_compile_options(mps_queue PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_queue
      tests/test_queue.c
  )

  target_link_libraries(test_queue PRIVATE
      mps_queue
  )

  target_compile_options(test_queue PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME queue
      COMMAND test_queue
  )

  add_library(mps_qos_queue STATIC
      src/mps_qos_queue.c
  )

  target_include_directories(mps_qos_queue PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mps_qos_queue PUBLIC
      mps_queue
      mps_topic
  )

  target_compile_options(mps_qos_queue PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_qos_queue
      tests/test_qos_queue.c
  )

  target_link_libraries(test_qos_queue PRIVATE
      mps_qos_queue
  )

  target_compile_options(test_qos_queue PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME qos_queue
      COMMAND test_qos_queue
  )

  add_library(mps_retain STATIC
      src/mps_retain.c
  )

  target_include_directories(mps_retain PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(mps_retain PUBLIC
      mps_message_pool
  )

  target_compile_options(mps_retain PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_executable(test_retain
      tests/test_retain.c
  )

  target_link_libraries(test_retain PRIVATE
      mps_retain
  )

  target_compile_options(test_retain PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Werror
  )

  add_test(
      NAME retain
      COMMAND test_retain
  )
