# c930/asic — SKY130 flow

**Status: the recorded September 2026 option, not the current first-silicon path.**
The vehicle being built is the GF180MCU test chip in
[`../asic_gf180mcu`](../asic_gf180mcu); start there for the silicon path. What
follows documents the SKY130 flow as it stands, for the record.

## What runs here

LibreLane 3 in the same pre-check image as the GF180 arms
(`ghcr.io/wafer-space/gf180mcu-precheck`). The PDK is a prebuilt sky130A fetched
once by `ciel` and handed to the flow with `--manual-pdk`, so no step of a run
reaches for a PDK. The version is not chosen by the launcher — it is read from the
engine's `pdk_hashes.yaml`, the commit the running LibreLane release pins.

```sh
SKY130_PDK_ROOT=/path/to/pdk ./run_librelane.sh --fetch-pdk   # once
SKY130_PDK_ROOT=/path/to/pdk ./run_librelane.sh -T Yosys.Synthesis
```

`make pdk`, `make synth`, `make pnr` and `make signoff` are the same entry points.
`librelane/config.yaml` carries the design configuration, and the source list is
the one the SoC simulates.

## Where the runs land

Every run gets its own directory under `librelane/runs/<tag>/`, named from the tag
the launcher prints (`sky130_<date>_<time>`) and holding one numbered step
directory per stage — `05-yosys-jsonheader`, `06-yosys-synthesis`, and so on —
each with its `state_out.json` once that stage completes. `make mapped` stops after
`dfflibmap` and writes a checkpoint netlist under `final/nl/`, for counting rather
than P&R.

## Elsewhere

- The repo README's "SKY130 flow" section carries the full description: the
  `Yosys.JsonHeader` memory behaviour, the `USE_SKY130_SRAM` macro mapping, and
  what the mapped checkpoint is and is not.
- [`../doc/GRX930_manufacturing_plan.md`](../doc/GRX930_manufacturing_plan.md) §3.1
  is where the measured area figures live.
