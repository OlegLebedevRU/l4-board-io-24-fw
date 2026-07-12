################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/app_freertos.c \
../Core/Src/board_led.c \
../Core/Src/channel_diagnostics.c \
../Core/Src/channel_map.c \
../Core/Src/channel_output.c \
../Core/Src/config_store.c \
../Core/Src/crc16.c \
../Core/Src/current_sense.c \
../Core/Src/di_service.c \
../Core/Src/dip_address.c \
../Core/Src/main.c \
../Core/Src/modbus_device.c \
../Core/Src/modbus_rtu.c \
../Core/Src/reset_reason.c \
../Core/Src/rs485_frame.c \
../Core/Src/rs485_transport.c \
../Core/Src/stm32g0xx_hal_msp.c \
../Core/Src/stm32g0xx_hal_timebase_tim.c \
../Core/Src/stm32g0xx_it.c \
../Core/Src/syscalls.c \
../Core/Src/sysmem.c \
../Core/Src/system_stm32g0xx.c \
../Core/Src/test_button.c \
../Core/Src/tic10x24.c \
../Core/Src/tic_frame.c \
../Core/Src/watchdog.c

OBJS += \
./Core/Src/app_freertos.o \
./Core/Src/board_led.o \
./Core/Src/channel_diagnostics.o \
./Core/Src/channel_map.o \
./Core/Src/channel_output.o \
./Core/Src/config_store.o \
./Core/Src/crc16.o \
./Core/Src/current_sense.o \
./Core/Src/di_service.o \
./Core/Src/dip_address.o \
./Core/Src/main.o \
./Core/Src/modbus_device.o \
./Core/Src/modbus_rtu.o \
./Core/Src/reset_reason.o \
./Core/Src/rs485_frame.o \
./Core/Src/rs485_transport.o \
./Core/Src/stm32g0xx_hal_msp.o \
./Core/Src/stm32g0xx_hal_timebase_tim.o \
./Core/Src/stm32g0xx_it.o \
./Core/Src/syscalls.o \
./Core/Src/sysmem.o \
./Core/Src/system_stm32g0xx.o \
./Core/Src/test_button.o \
./Core/Src/tic10x24.o \
./Core/Src/tic_frame.o \
./Core/Src/watchdog.o

C_DEPS += \
./Core/Src/app_freertos.d \
./Core/Src/board_led.d \
./Core/Src/channel_diagnostics.d \
./Core/Src/channel_map.d \
./Core/Src/channel_output.d \
./Core/Src/config_store.d \
./Core/Src/crc16.d \
./Core/Src/current_sense.d \
./Core/Src/di_service.d \
./Core/Src/dip_address.d \
./Core/Src/main.d \
./Core/Src/modbus_device.d \
./Core/Src/modbus_rtu.d \
./Core/Src/reset_reason.d \
./Core/Src/rs485_frame.d \
./Core/Src/rs485_transport.d \
./Core/Src/stm32g0xx_hal_msp.d \
./Core/Src/stm32g0xx_hal_timebase_tim.d \
./Core/Src/stm32g0xx_it.d \
./Core/Src/syscalls.d \
./Core/Src/sysmem.d \
./Core/Src/system_stm32g0xx.d \
./Core/Src/test_button.d \
./Core/Src/tic10x24.d \
./Core/Src/tic_frame.d \
./Core/Src/watchdog.d


# Each subdirectory must supply rules for building sources it contributes
Core/Src/%.o Core/Src/%.su Core/Src/%.cyclo: ../Core/Src/%.c Core/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m0plus -std=gnu11 -g3 -DDEBUG '-DCMSIS_device_header=<stm32g0xx.h>' -DUSE_HAL_DRIVER -DSTM32G071xx -c -I../Core/Inc -I../Drivers/STM32G0xx_HAL_Driver/Inc -I../Drivers/STM32G0xx_HAL_Driver/Inc/Legacy -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM0 -I../Drivers/CMSIS/Device/ST/STM32G0xx/Include -I../Drivers/CMSIS/Include -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfloat-abi=soft -mthumb -o "$@"

clean: clean-Core-2f-Src

clean-Core-2f-Src:
	-$(RM) ./Core/Src/app_freertos.cyclo ./Core/Src/app_freertos.d ./Core/Src/app_freertos.o ./Core/Src/app_freertos.su ./Core/Src/board_led.cyclo ./Core/Src/board_led.d ./Core/Src/board_led.o ./Core/Src/board_led.su ./Core/Src/channel_diagnostics.cyclo ./Core/Src/channel_diagnostics.d ./Core/Src/channel_diagnostics.o ./Core/Src/channel_diagnostics.su ./Core/Src/channel_map.cyclo ./Core/Src/channel_map.d ./Core/Src/channel_map.o ./Core/Src/channel_map.su ./Core/Src/channel_output.cyclo ./Core/Src/channel_output.d ./Core/Src/channel_output.o ./Core/Src/channel_output.su ./Core/Src/config_store.cyclo ./Core/Src/config_store.d ./Core/Src/config_store.o ./Core/Src/config_store.su ./Core/Src/crc16.cyclo ./Core/Src/crc16.d ./Core/Src/crc16.o ./Core/Src/crc16.su ./Core/Src/current_sense.cyclo ./Core/Src/current_sense.d ./Core/Src/current_sense.o ./Core/Src/current_sense.su ./Core/Src/di_service.cyclo ./Core/Src/di_service.d ./Core/Src/di_service.o ./Core/Src/di_service.su ./Core/Src/dip_address.cyclo ./Core/Src/dip_address.d ./Core/Src/dip_address.o ./Core/Src/dip_address.su ./Core/Src/main.cyclo ./Core/Src/main.d ./Core/Src/main.o ./Core/Src/main.su ./Core/Src/modbus_device.cyclo ./Core/Src/modbus_device.d ./Core/Src/modbus_device.o ./Core/Src/modbus_device.su ./Core/Src/modbus_rtu.cyclo ./Core/Src/modbus_rtu.d ./Core/Src/modbus_rtu.o ./Core/Src/modbus_rtu.su ./Core/Src/reset_reason.cyclo ./Core/Src/reset_reason.d ./Core/Src/reset_reason.o ./Core/Src/reset_reason.su ./Core/Src/rs485_frame.cyclo ./Core/Src/rs485_frame.d ./Core/Src/rs485_frame.o ./Core/Src/rs485_frame.su ./Core/Src/rs485_transport.cyclo ./Core/Src/rs485_transport.d ./Core/Src/rs485_transport.o ./Core/Src/rs485_transport.su ./Core/Src/stm32g0xx_hal_msp.cyclo ./Core/Src/stm32g0xx_hal_msp.d ./Core/Src/stm32g0xx_hal_msp.o ./Core/Src/stm32g0xx_hal_msp.su ./Core/Src/stm32g0xx_hal_timebase_tim.cyclo ./Core/Src/stm32g0xx_hal_timebase_tim.d ./Core/Src/stm32g0xx_hal_timebase_tim.o ./Core/Src/stm32g0xx_hal_timebase_tim.su ./Core/Src/stm32g0xx_it.cyclo ./Core/Src/stm32g0xx_it.d ./Core/Src/stm32g0xx_it.o ./Core/Src/stm32g0xx_it.su ./Core/Src/syscalls.cyclo ./Core/Src/syscalls.d ./Core/Src/syscalls.o ./Core/Src/syscalls.su ./Core/Src/sysmem.cyclo ./Core/Src/sysmem.d ./Core/Src/sysmem.o ./Core/Src/sysmem.su ./Core/Src/system_stm32g0xx.cyclo ./Core/Src/system_stm32g0xx.d ./Core/Src/system_stm32g0xx.o ./Core/Src/system_stm32g0xx.su ./Core/Src/test_button.cyclo ./Core/Src/test_button.d ./Core/Src/test_button.o ./Core/Src/test_button.su ./Core/Src/tic10x24.cyclo ./Core/Src/tic10x24.d ./Core/Src/tic10x24.o ./Core/Src/tic10x24.su ./Core/Src/tic_frame.cyclo ./Core/Src/tic_frame.d ./Core/Src/tic_frame.o ./Core/Src/tic_frame.su ./Core/Src/watchdog.cyclo ./Core/Src/watchdog.d ./Core/Src/watchdog.o ./Core/Src/watchdog.su

.PHONY: clean-Core-2f-Src

