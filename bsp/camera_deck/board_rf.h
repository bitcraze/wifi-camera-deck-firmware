/*
 * Copyright (c) 2024 Qualcomm Technologies, Inc. All rights reserved.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Copied from bsp/board/qcc74xdk/board_rf.h
 * in the QCC74x SDK (QCCSDK-QCC74x). License text:
 * LICENSES/BSD-3-Clause-Qualcomm.txt
 */

#ifndef __BOARD_RF_H__
#define __BOARD_RF_H__

enum board_ctl_ops {
  /* @ rf configuration start {  */
  BRD_CTL_RF_RESET_DEFAULT,

  BRD_CTL_RF_INIT_WLAN,
  BRD_CTL_RF_DEINIT_WLAN,

  BRD_CTL_RF_INIT_BZ,
  BRD_CTL_RF_DEINIT_BZ,

  BRD_CTL_RF_INIT_ALL,
  BRD_CTL_RF_DEINIT_ALL,

  BRD_CTL_RF_SET_XTAL,
  BRD_CTL_RF_SET_CAPCODE,
  /* } rf configuration end @ */

};

int board_rf_ctl(enum board_ctl_ops ops, ...);

#endif
