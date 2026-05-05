# QCCSDK patches

Keep patches against upstream CodeLinaro QCCSDK here when Owl cannot avoid SDK-side changes.

The goal is to minimize this directory and upstream or eliminate patches over time.

Current patches:

- `0001-owl-hardware-camera-support.patch`
  - DVP power/reset GPIO changes for Owl hardware
  - GC2145 resolution/pixel-clock changes used by the PoC
  - OV3660 and OV5640 sensor definitions from the oracle branch
  - image sensor scan updates to include the added sensors
  - optional console-disable support
