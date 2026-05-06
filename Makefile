SDK_DEMO_PATH ?= $(abspath .)
QCC74x_SDK_BASE ?= $(abspath deps/QCCSDK-QCC74x)

export QCC74x_SDK_BASE

CHIP ?= qcc743
BOARD ?= camera_deck
BOARD_DIR ?= $(abspath bsp)
CROSS_COMPILE ?= riscv64-unknown-elf-

export BOARD_DIR

include $(QCC74x_SDK_BASE)/project.build
