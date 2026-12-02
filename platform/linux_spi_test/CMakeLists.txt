cmake_minimum_required(VERSION 3.16)

project(linux_spi_test LANGUAGES C)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(linux_spi_test
    main.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_reliable_test
    reliable_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_retransmit_test
    retransmit_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_retry_exhaustion_test
    retry_exhaustion_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_reverse_reliable_test
    reverse_reliable_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_reverse_retransmit_test
    reverse_reliable_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_reverse_exhaustion_test
    reverse_reliable_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_simultaneous_reliable_test
    simultaneous_reliable_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

add_executable(linux_payload_crc_fault_test
    crc_fault_test.c ../../src/mps_crc16.c ../../src/mps_link_header.c
    ../../src/mps_message_pool.c ../../src/mps_frame.c ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c)

add_executable(linux_header_crc_fault_test
    crc_fault_test.c ../../src/mps_crc16.c ../../src/mps_link_header.c
    ../../src/mps_message_pool.c ../../src/mps_frame.c ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c)

add_executable(linux_phase_timeout_test
    phase_timeout_test.c ../../src/mps_crc16.c ../../src/mps_link_header.c
    ../../src/mps_message_pool.c ../../src/mps_frame.c ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c)

add_executable(linux_stm32_restart_test
    stm32_restart_test.c ../../src/mps_crc16.c ../../src/mps_link_header.c
    ../../src/mps_message_pool.c ../../src/mps_frame.c ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c)

target_include_directories(linux_spi_test PRIVATE
    ../../include
    ../../linux/include
)

target_include_directories(linux_reliable_test PRIVATE
    ../../include
    ../../linux/include
)

target_include_directories(linux_retransmit_test PRIVATE
    ../../include
    ../../linux/include
)

target_include_directories(linux_retry_exhaustion_test PRIVATE
    ../../include
    ../../linux/include
)

target_include_directories(linux_reverse_reliable_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_reverse_retransmit_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_reverse_exhaustion_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_simultaneous_reliable_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_payload_crc_fault_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_header_crc_fault_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_phase_timeout_test PRIVATE ../../include ../../linux/include)
target_include_directories(linux_stm32_restart_test PRIVATE ../../include ../../linux/include)

target_compile_options(linux_spi_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_options(linux_reliable_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_options(linux_retransmit_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_options(linux_retry_exhaustion_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_compile_options(linux_reverse_reliable_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_reverse_retransmit_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_reverse_exhaustion_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_simultaneous_reliable_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_payload_crc_fault_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_header_crc_fault_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_phase_timeout_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_options(linux_stm32_restart_test PRIVATE -Wall -Wextra -Wpedantic -Werror)

target_compile_definitions(linux_retransmit_test PRIVATE
    MPS_TEST_SUPPRESS_ACK_UNTIL_RETRY=1
)

target_compile_definitions(linux_retry_exhaustion_test PRIVATE
    MPS_TEST_SUPPRESS_ALL_ACKS=1
)

target_compile_definitions(linux_reverse_retransmit_test PRIVATE
    MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT=1
)

target_compile_definitions(linux_reverse_exhaustion_test PRIVATE
    MPS_TEST_SUPPRESS_ALL_OUTGOING_ACKS=1
)

target_compile_definitions(linux_payload_crc_fault_test PRIVATE
    MPS_TEST_CORRUPT_FIRST_PAYLOAD=1
)

target_compile_definitions(linux_header_crc_fault_test PRIVATE
    MPS_TEST_CORRUPT_FIRST_HEADER=1
)

add_executable(linux_spi_speed_test
    spi_speed_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

target_include_directories(linux_spi_speed_test PRIVATE
    ../../include
    ../../linux/include
)

target_compile_options(linux_spi_speed_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

add_executable(linux_kill_recovery_test
    kill_recovery_test.c
    ../../src/mps_crc16.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_frame.c
    ../../src/mps_sequence.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c
)

target_include_directories(linux_kill_recovery_test PRIVATE
    ../../include
    ../../linux/include
)

target_compile_options(linux_kill_recovery_test PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

#正式Linux Pub/Sub程序
add_executable(mps_linux_app
    ../../linux/src/main.c
    ../../linux/src/mps_linux_context.c
    ../../linux/src/mps_linux_app.c
    ../../linux/src/mps_linux_ota.c
    ../../linux/src/mps_linux_router.c
    ../../linux/src/mps_linux_spi_message.c
    ../../linux/src/mps_linux_message_pool.c
    ../../linux/src/mps_linux_queue.c
    ../../linux/src/mps_linux_qos_queue.c
    ../../linux/src/mps_linux_spi.c
    ../../linux/src/mps_linux_gpio.c
    ../../linux/src/mps_linux_transport.c

    ../../src/mps_crc16.c
    ../../src/mps_crc32.c
    ../../src/mps_frame.c
    ../../src/mps_link_header.c
    ../../src/mps_message_pool.c
    ../../src/mps_queue.c
    ../../src/mps_qos_queue.c
    ../../src/mps_sequence.c
    ../../src/mps_topic.c
)

target_include_directories(mps_linux_app PRIVATE
    ../../include
    ../../linux/include
)

target_compile_options(mps_linux_app PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_link_libraries(mps_linux_app PRIVATE
    Threads::Threads
)
