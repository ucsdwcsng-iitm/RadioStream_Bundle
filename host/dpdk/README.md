# Host streaming tools (compiled)

Three prebuilt programs that stream slots to/from the RFSoC over the QSFP link:

| Binary | Role | Needs |
|--------|------|-------|
| `dpdk_slot_transmission` | DPDK sender/receiver — talks to the FPGA over the NIC | DPDK **24.11** runtime, root, hugepages |
| `producer_dpdk` | Feeds DL IQ samples in over a Unix socket | plain libc |
| `consumer_dpdk` | Captures UL samples out to a file | plain libc |

All three read one shared config file, **`stream.cfg`**, so you configure an
experiment in one place — no recompiling.

## 1. Edit `stream.cfg`

```ini
layers        = 1      # 1,2,4,8  — MUST match the loaded bitstream
bandwidth     = 100    # 100|200|400 MHz — MUST match the loaded bitstream
num_slots     = 1000   # slots the sender transmits
slots_to_save = 2      # UL slots the consumer writes to disk
dl_input      = single_layer_5g.txt   # file to SEND from
ul_output     = ul_slot_data.bin      # file to SAVE captured samples to
```

> ⚠️ **`layers` and `bandwidth` must match the FPGA bitstream** you loaded with
> `fpga/board_setup.ipynb` (its `BW` = 100/200/400 MHz). A mismatch gives wrong
> slot sizes / no valid data. The binaries print the active values on startup —
> check them against the board.

## 2. Run — one terminal (recommended)

```bash
sudo ./run_stream.sh                 # uses ./stream.cfg, asks before starting
sudo ./run_stream.sh --config exp2.cfg
sudo ./run_stream.sh --check         # only verify the setup + show what it'll do
sudo ./run_stream.sh --yes           # skip the confirmation prompt
```

Before starting, `run_stream.sh` **checks your setup** — that DPDK is installed,
hugepages are reserved, the binaries and input file are present, and the config is
valid — and prints a plain-English summary (layers, bandwidth, how many slots it
will send, and where it will save the capture), reminding you the FPGA bitstream
must match `bandwidth`. If anything's missing it tells you how to fix it and stops.
Use `--check` to run just the checks without starting.

It then starts the consumer (UL capture) and producer (DL feed) in the background,
and runs the DPDK sender in the foreground. The sender **self-stops** after
`num_slots`; the consumer then flushes its capture to `ul_output`. Press **Ctrl-C**
to stop early — the script cleans up all three and removes the sockets. The two
background programs log to `consumer.log` / `producer.log`.

Core pinning / EAL args can be overridden by environment:

```bash
DPDK_LCORES=4-7 CONSUMER_CORE=2 PRODUCER_CORE=3 sudo ./run_stream.sh
```

> One experiment at a time: on cleanup the script reaps any `consumer_dpdk` /
> `producer_dpdk` by name.

## 2b. Run manually (three terminals)

If you'd rather drive them yourself:

```bash
taskset -c 2 ./consumer_dpdk                                                        # T1: capture
sudo ./dpdk_slot_transmission -l 4-7 -n 4 --proc-type=auto -a 0000:65:00.0          # T2: sender (root)
sudo taskset -c 3 ./producer_dpdk                                                   # T3: DL feed
```

Each binary reads `./stream.cfg` by default; override with `--config <file>` or
`STREAM_CFG=<file>`. For the DPDK sender, app args go **after** the `--` separator:

```bash
sudo ./dpdk_slot_transmission -l 4-7 -a 0000:65:00.0 -- --config ./exp2.cfg
```

## 3. Analyze

The capture (`ul_output`) is analyzed with the MATLAB tools in
[`../../analysis/`](../../analysis/). See [`../../docs/04_send_capture.md`](../../docs/04_send_capture.md).

## Portability note

`dpdk_slot_transmission` is dynamically linked against **DPDK 24.11** (`librte_*.so.25`).
It runs on hosts with a matching DPDK runtime. On a different DPDK version, rebuild
from source (kept in your private repo; not distributed here) with:

```bash
make CC=gcc PKG_CONFIG=/usr/bin/pkg-config \
     PKG_CONFIG_PATH=/usr/local/lib/x86_64-linux-gnu/pkgconfig
```

The two socket tools depend only on libc and are portable across Linux hosts.
