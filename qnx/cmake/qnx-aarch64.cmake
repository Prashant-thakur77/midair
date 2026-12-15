# Cross-compile MIDAIR for QNX 8.0 on aarch64 (Raspberry Pi 5).
# Source qnxsdp-env.sh first so QNX_HOST and QNX_TARGET are set.
set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_VERSION 800)
set(CMAKE_SYSTEM_PROCESSOR aarch64le)
set(MIDAIR_QNX_ARCH ntoaarch64le)

set(CMAKE_SYSROOT $ENV{QNX_TARGET})
set(CMAKE_C_COMPILER $ENV{QNX_HOST}/usr/bin/qcc)
set(CMAKE_C_COMPILER_TARGET gcc_${MIDAIR_QNX_ARCH})
set(CMAKE_AR $ENV{QNX_HOST}/usr/bin/ntoaarch64-ar)          # qcc calls the target ntoaarch64le, binutils ntoaarch64
set(CMAKE_RANLIB $ENV{QNX_HOST}/usr/bin/ntoaarch64-ranlib)

set(CMAKE_FIND_ROOT_PATH $ENV{QNX_TARGET} $ENV{QNX_TARGET}/${CMAKE_SYSTEM_PROCESSOR})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
