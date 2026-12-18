# Copyright (c) 2024 Qualcomm Technologies, Inc. All rights reserved.
# Copyright (c) 2026 Bitcraze AB
# SPDX-License-Identifier: BSD-3-Clause
#
# Derived from examples/peripherals/mjpeg/mjpeg_cam_normal/Makefile
# in the QCC74x SDK (QCCSDK-QCC74x). License text:
# LICENSES/BSD-3-Clause-Qualcomm.txt

SDK_DEMO_PATH ?= $(abspath .)
QCC74x_SDK_BASE ?= $(abspath deps/QCCSDK-QCC74x)

export QCC74x_SDK_BASE

CHIP ?= qcc743
BOARD ?= camera_deck
BOARD_DIR ?= $(abspath bsp)
CROSS_COMPILE ?= riscv64-unknown-elf-

export BOARD_DIR

include $(QCC74x_SDK_BASE)/project.build
