# npu-web

Written by `.github/workflows/npu-web.yml` and force-pushed on every passing build:
`c930_npu_top` Verilated and compiled to WebAssembly, with the API in
`c930/sim/web/npu_web.h`. Its transcript (`transcript.txt`) was printed byte for byte
the same natively, by the WebAssembly C test and through this module.
Source commit: 7debb806ae2c17997ccfba6ef1e8d0d9ec8baab6.
