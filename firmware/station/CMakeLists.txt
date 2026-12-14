# MIDAIR station box firmware (NUCLEO-H743ZI2, Cortex-M7).
# cmake -S firmware/station -B build-fw/station -DCMAKE_TOOLCHAIN_FILE=firmware/cmake/arm-none-eabi.cmake
cmake_minimum_required(VERSION 3.20)
project(midair_station C ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(DEPS ${ROOT}/.deps)
set(HAL ${DEPS}/stm32h7xx_hal_driver)
set(DEV ${DEPS}/cmsis_device_h7)
if(NOT EXISTS ${HAL}/Src/stm32h7xx_hal.c)
  message(FATAL_ERROR "run scripts/fetch-fw-deps.sh first")
endif()

set(CPU -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)
add_compile_options(${CPU} -ffunction-sections -fdata-sections -O2 -g)
add_compile_definitions(STM32H743xx USE_HAL_DRIVER)
add_link_options(${CPU} -T${CMAKE_CURRENT_SOURCE_DIR}/stm32h743zi.ld -Wl,--gc-sections
                 --specs=nano.specs --specs=nosys.specs -Wl,-Map=station.map -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments)

set(HAL_SRC hal hal_cortex hal_rcc hal_rcc_ex hal_pwr hal_pwr_ex hal_gpio hal_exti hal_dma hal_dma_ex
            hal_adc hal_adc_ex hal_tim hal_tim_ex hal_eth hal_eth_ex hal_uart hal_uart_ex hal_flash hal_flash_ex)
list(TRANSFORM HAL_SRC PREPEND ${HAL}/Src/stm32h7xx_)
list(TRANSFORM HAL_SRC APPEND .c)
add_library(st_hal STATIC ${HAL_SRC} ${DEV}/Source/Templates/system_stm32h7xx.c)
target_include_directories(st_hal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${HAL}/Inc ${DEV}/Include
                           ${DEPS}/CMSIS_5/CMSIS/Core/Include)

add_executable(station.elf main.c st_logic.c
  ${ROOT}/qnx/common/sv.c ${ROOT}/qnx/common/goose.c ${ROOT}/qnx/common/ber.c
  ${DEV}/Source/Templates/gcc/startup_stm32h743xx.s)
target_include_directories(station.elf PRIVATE ${ROOT}/qnx/common)
target_compile_options(station.elf PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Werror -Wshadow>)
target_link_libraries(station.elf PRIVATE st_hal m)
add_custom_command(TARGET station.elf POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary station.elf station.bin
  COMMAND ${CMAKE_SIZE} station.elf)
