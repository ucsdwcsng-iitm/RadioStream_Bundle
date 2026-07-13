# 00 · Dependencies

Everything you need to install, grouped by the **three machines** involved. Only
install what matches the parts you'll use. Versions are called out where they
actually matter (⚠️ = version-critical).

---

## A. Host server (x86-64) — runs the streaming binaries

To **run** the shipped binaries (`host/dpdk/`):

| Dependency | Version | Why | Install |
|-----------|---------|-----|---------|
| Linux x86-64 | tested on **Ubuntu 22.04** | host OS | — |
| **DPDK runtime** | ⚠️ **24.11** (`librte_*.so.25`) | `dpdk_slot_transmission` is dynamically linked to it | build 24.11 from source, or a distro/package that ships it |
| glibc + libpthread + librt | any modern | `producer_dpdk` / `consumer_dpdk` (sockets, threads, `mlock`) | preinstalled |
| `taskset` (util-linux) | any | CPU pinning in `run_stream.sh` | preinstalled |
| root / `sudo` | — | DPDK + `mlock` of the capture buffer | — |
| Hugepages | ≥ a few hundred × 2 MB | DPDK memory | `echo 1024 \| sudo tee /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages` |
| NIC bound to a DPDK driver | `vfio-pci` (or `igb_uio`) | DPDK takes over the NIC | `dpdk-devbind.py` |
| NIC features | **RS-FEC on, MTU 9000** | must match the FPGA CMAC | `ethtool` — see [02_server_setup.md](02_server_setup.md) |

> ⚠️ **DPDK version is critical.** The shipped `dpdk_slot_transmission` needs a
> **24.11** runtime — a different major version won't load (`librte_*.so` ABI
> mismatch). Ubuntu 22.04's `apt` DPDK is 21.11 and will **not** work with the
> prebuilt binary. If you only have another version, rebuild from source (below).
> The two socket tools have no DPDK dependency and run anywhere.

To **rebuild** the binaries (only if your DPDK differs — source is not shipped in
this bundle, keep it in your private repo):

| Tool | Version | Install (Ubuntu) |
|------|---------|------------------|
| `gcc` | ⚠️ 11.4 used; any C11 gcc | `sudo apt install build-essential` |
| `make` | any | `build-essential` |
| `pkg-config` | any | `sudo apt install pkg-config` |
| `libdpdk-dev` | ⚠️ **match your DPDK 24.11** | build DPDK 24.11 from source with meson/ninja |

```bash
# in host/dpdk/src/
make CC=gcc PKG_CONFIG=/usr/bin/pkg-config \
     PKG_CONFIG_PATH=/usr/local/lib/x86_64-linux-gnu/pkgconfig
```
> Note: a conda/radioconda environment can shadow the system `pkg-config` and hide
> DPDK — run `conda deactivate` (or use the explicit paths above) if it can't find
> `libdpdk`.

---

## B. RFSoC 4x2 board — loads the bitstream

Runs `fpga/board_setup.ipynb`:

| Dependency | Version | Why | Install |
|-----------|---------|-----|---------|
| PYNQ image for RFSoC 4x2 | ⚠️ **3.x** <!-- TODO: confirm the exact PYNQ version you flash --> | board OS + Jupyter + `pynq` | flash the RFSoC 4x2 SD image |
| `pynq` (Python) | ships with the image | `Overlay`, `MMIO` | preinstalled on the image |
| **`rfsoc_qsfp_offload`** | (StrathSDR overlay) | provides the `Overlay` class + CMAC/RFDC drivers used by the notebook | `pip install` on the board <!-- TODO: pin the source/version you use --> |
| Python 3 stdlib (`os`, `gzip`, `shutil`) | — | decompress + load the `.bit.gz` | preinstalled |

No Vivado is needed — the FPGA ships as compiled bitstreams.

---

## C. Analysis workstation — reads captured samples

To read a capture into per-layer IQ with `analysis/read_captured_samples.m`:

| Dependency | Version | Why |
|-----------|---------|-----|
| MATLAB **or** GNU Octave | any recent | the reader uses only base functions (`fopen`/`fread`/`typecast`/`reshape`) — **no toolboxes** |

Everything downstream of the reader is your own code — this bundle intentionally
ships just the reader, not a processing chain.

---

## Quick "am I ready?" check (host)

The launcher checks most host prerequisites for you and tells you what's missing:

```bash
sudo ./host/dpdk/run_stream.sh --check
```
It verifies DPDK is present, hugepages are reserved, the binaries and input file
exist, and the config is valid — then prints what it would do, without starting.
