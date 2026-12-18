/*
 * Copyright (c) 2024 Qualcomm Technologies, Inc. All rights reserved.
 * Copyright (c) 2026 Bitcraze AB
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Derived from examples/peripherals/mjpeg/mjpeg_cam_normal/jpeg_head.h
 * in the QCC74x SDK (QCCSDK-QCC74x). License text:
 * LICENSES/BSD-3-Clause-Qualcomm.txt
 */

#pragma once

#include "stdint.h"

#define YUV_MODE_400				1
#define YUV_MODE_420				2
#define YUV_MODE_422				3

extern uint32_t jpeg_head_create(uint8_t type, uint8_t q, int width, int height, uint8_t *out);