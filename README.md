# RFSoC 4x2 ↔ x86 Streaming Platform

A streaming interface between an **RFSoC 4x2** board and an **x86 server** for
transmitting and capturing RF samples. Use it to play a waveform out of the DACs,
capture the ADCs back on the host, and analyze the result — over 100/200/400 MHz
bandwidths, single- or multi-channel (MIMO).

> **Who this is for:** lab members and paper-reproducers who have an RFSoC 4x2 in
> hand and want to reuse this codebase to send and capture samples. If you just
> want to flash a prebuilt bitstream and stream, you do **not** need Vivado —
> skip straight to [docs/03_program_fpga.md](docs/03_program_fpga.md).

---

## The 5-minute path (prebuilt bitstream)

0. **Dependencies** — install what each machine needs (DPDK 24.11, PYNQ, MATLAB toolboxes). → [docs/00_dependencies.md](docs/00_dependencies.md)
1. **Hardware** — cable the RFSoC 4x2 to the host NIC. → [docs/01_hardware_setup.md](docs/01_hardware_setup.md)
2. **Server** — install DPDK, set up hugepages, bind the NIC. → [docs/02_server_setup.md](docs/02_server_setup.md)
3. **Program the FPGA** — flash a prebuilt `.bit` (100/200/400 MHz). → [docs/03_program_fpga.md](docs/03_program_fpga.md)
4. **Send & capture** — run the sender, capture the ADCs, analyze. → [docs/04_send_capture.md](docs/04_send_capture.md)
5. **Stuck?** → [docs/05_troubleshooting.md](docs/05_troubleshooting.md)

---

## What's in the bundle

| Path | What it is | You need it if… |
|------|-----------|-----------------|
| [`fpga/bitstreams/`](fpga/bitstreams/) | **Prebuilt bitstreams** (`.bit.gz` + `.hwh`) for 100/200/400 MHz | …you're flashing the FPGA (always) |
| [`fpga/board_setup.ipynb`](fpga/board_setup.ipynb) | Board-side Jupyter: load overlay, start CMAC, configure RFDC | …you're bringing the board up (run on the RFSoC) |
| [`host/dpdk/`](host/dpdk/) | Compiled DPDK sender/receiver + `run_stream.sh` — the send/capture datapath | …you're streaming slots to/from the FPGA |
| [`analysis/read_captured_samples.m`](analysis/read_captured_samples.m) | Basic MATLAB/Octave reader: capture file → per-layer IQ (by layers + Nyquist zone) | …you're loading a capture to process with your own code |
| [`examples/data/`](examples/data/) | One sample waveform to stream end-to-end | …you want something to run before generating your own |

> **Note:** the FPGA is distributed as **compiled bitstreams only** — no HDL/Vivado
> source is included. To flash and stream you never need Vivado.

## Architecture at a glance

```
  ┌─────────────────┐        Ethernet (raw/DPDK)        ┌──────────────────┐
  │   x86 SERVER    │  ── TX slots ──────────────────▶  │   RFSoC 4x2      │
  │                 │                                    │                  │
  │  host/dpdk  ────┼──────────────────────────────────▶│  DAC ─▶ RF out   │
  │                 │                                    │  ADC ◀─ RF in    │
  │  analysis (MAT) │  ◀──────────────── RX samples ──── │  (100/200/400MHz)│
  └─────────────────┘                                    └──────────────────┘
```

## Requirements (summary — full list & versions in [docs/00_dependencies.md](docs/00_dependencies.md))

- **Hardware:** RFSoC 4x2 board, x86 host with a DPDK-capable NIC, cabling/clocking → `docs/01`
- **Server:** Linux + DPDK (hugepages, NIC bound to a DPDK driver), `pkg-config libdpdk` → `docs/02`
- **FPGA (flash):** RFSoC PYNQ image + the `rfsoc_qsfp_offload` package; run `fpga/board_setup.ipynb` — no Vivado needed → `docs/03`
- **Analysis:** MATLAB or Octave — the reader `analysis/read_captured_samples.m` needs no toolboxes → `docs/00`

## License & third-party

Released under the [MIT License](LICENSE). Vendor documents (RFSoC / DDR datasheets)
are **not** redistributed here — see [fpga/Resources/DATASHEETS.md](fpga/Resources/DATASHEETS.md)
for links.
