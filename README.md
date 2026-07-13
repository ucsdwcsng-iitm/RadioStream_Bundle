# RadioStream — RFSoC 4x2 ↔ x86 Sample Streaming

RadioStream is a wideband, multi-antenna SDR platform built on the RFSoC: it streams
IQ samples between the radio and an x86 host over a 100 Gbps link, with the **FPGA**
— not the host — keeping radio timing. This bundle is the **RFSoC 4x2** build of that
platform, packaged so you can reproduce it without any HDL work. You play a waveform
out of the DACs, capture the ADCs back on the host, and read the result — at 100 /
200 / 400 MHz bandwidth, single- or multi-layer (MIMO, up to 8 streams). The FPGA
ships as prebuilt bitstreams and the host tools as compiled binaries; no Vivado, no
kernel drivers to write.

---

## The big picture — what you're setting up and why

This platform moves IQ data between two machines that operate on very different
clocks, as fast as the radio produces it. On one side is the **RFSoC 4x2**, whose
DACs transmit RF and whose ADCs receive it, all driven by a deterministic sampling
clock. On the other is an **x86 server**, where you generate the waveform to transmit
and where you want the captured samples to land — but a general-purpose OS can't hit
hard real-time deadlines. The two are joined by a **100 Gbps QSFP Ethernet link**,
driven by **DPDK** (a kernel-bypass framework) on the host and a **100G Ethernet MAC
(CMAC)** on the FPGA, because ordinary networking can't sustain raw ADC/DAC rates.

The trick that makes this reliable is that the **FPGA owns the timeline, not the
host.** The FPGA divides time into fixed-length **slots** (0.5 ms) and tells the host
when each one occurs. Every slot is either **downlink (DL)** — the host sends samples
that the FPGA plays out the DACs — or **uplink (UL)** — the FPGA captures the ADCs and
sends those samples back — and all data on the link is tagged by slot so the two ends
stay aligned even though the host runs asynchronously. This is why the datapath is
counted in **slots** (`num_slots` to send, `slots_to_save` to keep) rather than raw
time.

On the host, that timeline is served by **three cooperating programs** — which is
exactly what this bundle ships:

- **`dpdk_slot_transmission`** — the *host controller*. It runs the fast DPDK link to
  the FPGA: follows the slot timing, packetizes DL samples, and receives UL samples.
- **`producer_dpdk`** — feeds your **DL waveform file** into the controller over a
  local UNIX socket (the "external application" on the transmit side).
- **`consumer_dpdk`** — drains the **UL samples** back out of the controller over a
  second local socket and writes them to a file you can read in MATLAB/Octave.

So one run looks like this: `producer` reads your DL file → `dpdk_slot_transmission`
sends it slot-by-slot to the FPGA → DACs transmit → ADCs capture → the FPGA streams
UL samples back → `consumer` writes them to disk → you load them in MATLAB.

That flow is why each setup step exists: you **wire and clock the hardware** so the
link and the radio work; you **prepare the server** so DPDK can take over the NIC and
match the FPGA's link settings (hugepages, driver binding, RS-FEC, jumbo frames — get
these wrong and the link never comes up); you **program the FPGA** with a bitstream
that both fixes the sampling bandwidth and brings up the CMAC; and you **run the
datapath** and **read the capture** using settings that agree with the bitstream.
One rule ties it all together:

> **The golden rule.** Three settings — **bandwidth** (100/200/400 MHz),
> **number of layers** (1/2/4/8), and **Nyquist zone** (1/2) — must be *consistent*
> across the **FPGA bitstream**, the host **`stream.cfg`**, and the **reader**. If
> they disagree, the link may still run but the samples are meaningless.

Follow the parts below in order. Steps that only you can fill in (your exact NIC
model, PCIe address, board IP, etc.) are marked `<!-- TODO -->`.

---

## What's in this bundle

| Path | What it is |
|------|-----------|
| `fpga/bitstreams/{100,200,400}MHz/` | Prebuilt bitstreams (`.bit.gz`) + `.hwh` — one per bandwidth |
| `fpga/board_setup.ipynb` | Board-side Jupyter notebook: load bitstream, start CMAC, configure RFDC |
| `host/dpdk/dpdk_slot_transmission` | The host controller — the DPDK link to the FPGA |
| `host/dpdk/producer_dpdk` | Feeds your DL waveform to the controller (transmit side) |
| `host/dpdk/consumer_dpdk` | Drains UL samples from the controller to a file (capture side) |
| `host/dpdk/run_stream.sh` + `stream.cfg` | One-terminal launcher + the shared runtime config |
| `analysis/read_captured_samples.m` | Basic MATLAB/Octave reader: capture file → per-layer IQ |
| `examples/data/` | One sample DL waveform to try end-to-end |

```
      x86 SERVER                                            RFSoC 4x2
  ┌────────────────────────────┐                      ┌──────────────────┐
  │ producer ─┐                │   100G QSFP (DPDK)    │                  │
  │           ├─ dpdk_slot_ ───┼── DL samples ──────▶  │  DAC ─▶ RF out   │
  │ consumer ─┘  transmission  │                       │  ADC ◀─ RF in    │
  │  (local sockets) (controller) ◀── UL samples ──────┤  (100/200/400MHz)│
  │        │                   │   slot-tick timing    │                  │
  │   read (MATLAB)            │                       │  FPGA = timebase │
  └────────────────────────────┘                      └──────────────────┘
```

---

## What you need to install

Three machines are involved; install only what matches the parts you'll touch.
⚠️ = version-critical.

**Host server (x86-64, Linux — tested on Ubuntu 22.04)**
- ⚠️ **DPDK 24.11 runtime** — the shipped `dpdk_slot_transmission` is dynamically
  linked to `librte_*.so.25`. A different major version **won't load**; Ubuntu
  22.04's `apt` DPDK (21.11) will **not** work. Build 24.11 from source, or run on
  a host that already has it. (The two socket tools need only glibc and run anywhere.)
- `taskset` (util-linux), `root`/`sudo`, and hugepages — all used at run time.
- To *rebuild* the binaries (only if your DPDK differs): `gcc`, `make`, `pkg-config`,
  and `libdpdk-dev` matching your DPDK. Host source is not shipped in this bundle.

**RFSoC 4x2 board**
- ⚠️ **PYNQ image for RFSoC 4x2** <!-- TODO: confirm the exact PYNQ version --> —
  provides Jupyter and the `pynq` Python package.
- **`rfsoc_qsfp_offload`** (StrathSDR overlay package) — provides the `Overlay`
  class + CMAC/RFDC drivers the notebook uses. `pip install` on the board.
  <!-- TODO: pin the source/version you install -->
- No Vivado — the FPGA ships as compiled bitstreams.

**Analysis workstation**
- **MATLAB or GNU Octave** (any recent version). The reader uses only base functions
  (`fopen`/`fread`/`typecast`/`reshape`) — **no toolboxes**. Everything downstream of
  the reader is your own code.

---

## Part A — Connect the hardware

**Why:** nothing works until the RFSoC and the host NIC are physically linked and
clocked, and the RF ports are connected the way your experiment expects.

1. **Bill of materials**

   | Item | Spec |
   |------|------|
   | RFSoC board | RFSoC 4x2 (Gen3, XCZU48DR) |
   | Host server | x86-64, Linux, with a DPDK-capable NIC |
   | Host NIC | Mellanox (ConnectX) <!-- TODO: confirm model, e.g. CX5/CX6 -->; **RS-FEC capable** |
   | Cabling | <!-- TODO: SFP+/QSFP DAC cable or fiber, speed --> |
   | Clocking / reference | <!-- TODO: on-board LMK vs external 10 MHz ref (needed for MIMO phase coherency) --> |
   | Programming | USB-JTAG or SD card |

2. **Link the QSFP:** connect the RFSoC QSFP port to the host NIC port.
   <!-- TODO: which RFSoC port → which NIC port; note the NIC PCIe address, used as
        `-a 0000:65:00.0` in the DPDK commands. -->

3. **RF connections:** wire the DAC/ADC SMAs (loopback for a bench test, or antennas).
   <!-- TODO: which DAC tile/channel → which SMA; channel ordering for MIMO. -->

4. **Verify the link is seen** (after the server is set up and the FPGA is programmed):
   ```bash
   lspci | grep -i eth                       # NIC visible on PCIe
   ethtool ethX | grep -E 'Speed|Link detected'
   ```

---

## Part B — Set up the server

**Why:** DPDK bypasses the kernel and drives the NIC directly, so you must reserve
hugepage memory, hand the NIC to a DPDK driver, and set the link options (RS-FEC +
jumbo frames) to exactly match what the FPGA expects — or the link won't come up.

1. **Install DPDK 24.11** (see "What you need to install"). Confirm it's visible:
   ```bash
   pkg-config --modversion libdpdk          # expect 24.11
   ```
   > If a conda/radioconda environment shadows `pkg-config` and hides DPDK, run
   > `conda deactivate` first.

2. **Reserve hugepages:**
   ```bash
   echo 1024 | sudo tee /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages
   grep Huge /proc/meminfo
   ```

3. **Bind the NIC to a DPDK driver:**
   ```bash
   dpdk-devbind.py --status                              # find the PCIe address
   sudo dpdk-devbind.py --bind=vfio-pci 0000:65:00.0     # <-- TODO: your PCIe addr
   ```

4. **Match the FPGA's link options — RS-FEC + jumbo frames** (the FPGA CMAC uses
   both; a mismatch drops packets or never links):
   ```bash
   sudo ip link set ethX mtu 9000                # jumbo frames
   sudo ethtool --set-fec ethX encoding rs       # RS-FEC (Mellanox/ConnectX)
   sudo ethtool --show-fec ethX                   # verify
   ```

5. *(Recommended)* **Isolate CPU cores** for lower jitter — the binaries are pinned
   with `taskset`. <!-- TODO: which cores you isolate on your host -->

The three programs in `host/dpdk/` are **precompiled** — nothing to build.

---

## Part C — Program the FPGA

**Why:** the bitstream both fixes the sampling **bandwidth** (a separate bitstream
per 100/200/400 MHz) and instantiates the 100G Ethernet MAC. Loading it and bringing
up the CMAC (with RS-FEC on) is what makes the QSFP link come alive.

1. **Pick the bitstream for your bandwidth** — each folder has the gzipped bitstream
   and its matching `.hwh` (keep them together; PYNQ needs the `.hwh` beside the `.bit`):

   | Bandwidth | File |
   |-----------|------|
   | 100 MHz | `fpga/bitstreams/100MHz/eth_project_wrapper.bit.gz` |
   | 200 MHz | `fpga/bitstreams/200MHz/eth_project_wrapper.bit.gz` |
   | 400 MHz | `fpga/bitstreams/400MHz/eth_project_wrapper.bit.gz` |

   Bitstreams are gzipped (34 MB → ~4.6 MB; the 34 MB is fixed by the XCZU48DR
   device). The notebook decompresses automatically, or do it manually:
   ```bash
   gunzip -k fpga/bitstreams/200MHz/eth_project_wrapper.bit.gz   # -k keeps the .gz
   ```

2. **Copy** `fpga/board_setup.ipynb` and the `fpga/bitstreams/` folder onto the board,
   boot the RFSoC into its PYNQ image, and open `http://<board_ip>/lab`.

3. **Run `board_setup.ipynb`** — set `BW` (100/200/400 MHz) at the top and run all
   cells. It decompresses the bitstream, loads the overlay, enables RS-FEC and starts
   the CMAC, and configures the RFDC (Nyquist zone + decimation/interpolation). The
   core of it:
   ```python
   from rfsoc_qsfp_offload.overlay import Overlay
   ol = Overlay("eth_project_wrapper.bit", ignore_version=True)   # .hwh beside it
   ol.cmac_usplus_0.mmio.write(0x107C, 0x3)   # RS-FEC enable (rx+tx)
   ol.cmac_usplus_0.mmio.write(0x1000, 0x7)   # RS-FEC indication/correction
   ol.cmac_usplus_0.start()                    # start the 100G CMAC
   ```

4. **Verify:** `ol.is_loaded()` returns `True`, and after `cmac_usplus_0.start()` the
   host NIC shows the link up (`ethtool ethX | grep -i 'link detected'`).

> Remember the golden rule: the `BW` and layer count you use here must match
> `bandwidth` and `layers` in the host's `stream.cfg` (Part D).

---

## Part D — Send & capture samples

**Why:** this is the actual experiment — the host sends your DL waveform to the DACs
and saves the UL samples the ADCs produced. One config file drives all three programs
so the settings can't drift apart.

1. **Configure the run** — edit `host/dpdk/stream.cfg`:
   ```ini
   layers        = 1                    # 1,2,4,8   — MUST match the bitstream
   bandwidth     = 100                  # 100|200|400 MHz — MUST match the bitstream
   num_slots     = 1000                 # slots to transmit
   slots_to_save = 2                    # UL slots to capture
   dl_input      = single_layer_5g.txt  # file to SEND from (interleaved hex IQ, one/line)
   ul_output     = ul_slot_data.bin     # file to SAVE captured samples to
   ```
   A ready-made single-layer / 100 MHz waveform is in `examples/data/`. Generate your
   own DL waveform with your own tooling.

2. **Run the whole datapath from one terminal:**
   ```bash
   cd host/dpdk
   sudo ./run_stream.sh              # asks before starting
   sudo ./run_stream.sh --check      # only verify the setup + show what it'll do
   sudo ./run_stream.sh --yes        # skip the confirmation prompt
   ```
   Before starting, `run_stream.sh` **checks your setup** (DPDK present, hugepages
   reserved, binaries + input file present, config valid) and prints a plain-English
   summary — how many slots it will send and where it will save the capture — then
   waits for you to confirm. It starts the consumer (UL capture) and producer (DL
   feed) in the background and runs the DPDK sender in the foreground; the sender
   **self-stops** after `num_slots`, and the consumer writes `ul_output`. **Ctrl-C**
   stops early and cleans everything up. Override core pinning with
   `DPDK_LCORES=4-7 CONSUMER_CORE=2 PRODUCER_CORE=3 sudo ./run_stream.sh`.

   <details>
   <summary>Prefer to drive the three programs by hand (three terminals)?</summary>

   ```bash
   taskset -c 2 ./consumer_dpdk                                                   # T1: capture
   sudo ./dpdk_slot_transmission -l 4-7 -n 4 --proc-type=auto -a 0000:65:00.0     # T2: sender
   sudo taskset -c 3 ./producer_dpdk                                              # T3: DL feed
   ```
   Each reads `./stream.cfg` by default (`--config <file>` or `STREAM_CFG=<file>` to
   override). For the DPDK sender, app args go **after** the `--`:
   `sudo ./dpdk_slot_transmission -l 4-7 -a 0000:65:00.0 -- --config ./exp2.cfg`.
   </details>

---

## Part E — Read the capture

**Why:** the capture file is raw interleaved `int16` words. The reader de-multiplexes
it into per-layer complex IQ — which is why it needs the same **layers** and
**Nyquist zone** you used everywhere else.

```matlab
cd analysis
% args: file, num_layers (1/2/4/8), ny_zone (1/2) — MUST match stream.cfg + bitstream
iq = read_captured_samples('../host/dpdk/ul_slot_data.bin', 1, 2);

plot(real(iq(1,:)));                                  % layer 1, real part
% phase offset between layers 1 and 2 (multi-layer captures):
% phi12 = rad2deg(angle(sum(iq(1,:) .* conj(iq(2,:)))));
```

`iq` is `[num_layers x N]` — row `k` is layer `k`. Everything after this point is
your own processing.

---

## Troubleshooting

**Packet drops during streaming** (historically on the UL/ADC→host path):
- **RS-FEC mismatch** — the FPGA CMAC has RS-FEC on; the initial-packet-drop went
  away once the **Mellanox NIC was also set to RS-FEC**. If the first PDU of each
  slot drops, check NIC FEC first.
- **NIC MTU not raised** for jumbo frames — large frames get dropped (set MTU 9000).
- *(For reference — already fixed in the bitstream:)* all UL frames are unified to
  `(128+1)×64 B` and the slot-tick padded by `128×64 B`, so every frame looks
  identical to the NIC.

**TX works but RX doesn't** (differs across hosts): suspect NIC RS-FEC/offload
settings first, then MTU, then hugepage/core-isolation config.

**DPDK won't start:**
- `No free hugepages` → redo Part B step 2.
- `Cannot find device` → NIC not bound to `vfio-pci`; re-run `dpdk-devbind.py`.
- Wrong PCIe address in `-a` → confirm with `dpdk-devbind.py --status`.
- Can't find `libdpdk` when rebuilding → a conda env is shadowing `pkg-config`;
  `conda deactivate`.

**Bitstream flashes but nothing streams:**
- Confirm it's programmed (`ol.is_loaded()` is `True`).
- Check the link is up (`ethtool`).
- Verify clocking/reference for multi-layer coherency.

**MIMO phase incoherency / slot jitter:** verify a common reference clock across
tiles. <!-- TODO: reference-clock / capture-alignment requirement + expected jitter bound -->

---

## License & third-party

Released under the [MIT License](LICENSE). Vendor documents (RFSoC / DDR datasheets)
are **not** redistributed — see [fpga/Resources/DATASHEETS.md](fpga/Resources/DATASHEETS.md)
for links.
