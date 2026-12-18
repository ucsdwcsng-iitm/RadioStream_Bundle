# RadioStream: RFSoC 4x2 to PC sample streaming

RadioStream streams IQ samples between an RFSoC 4x2 board and an x86 computer over a 100 Gb/s link, in real time and without gaps. You can
transmit your own waveform, record the receivers, or connect your own program to both directions.

| | This release |
|---|---|
| Sample rate | 122.88 MS/s per channel (100 MHz version) |
| Channels | 1, 2 or 4: up to 4 receivers (UL) and 2 transmitters (DL), also at the same time |
| Timing | slots of 0.5 ms, kept by the FPGA; every slot has a frame and a slot number |

> **The 200 MHz and 400 MHz versions will be available soon.**

![Block diagram](docs/img/system.svg)

| Path | What it is |
|---|---|
| `fpga/bitstreams/100MHz/` | bitstream and its description (`.hwh`) |
| `host/program_board.sh` | programs the board from the computer, with the address and login in `stream.cfg` |
| `fpga/program_fpga.py` | the part of it that runs on the board |
| `fpga/board_setup.ipynb` | backup: programs the board from Jupyter on the board |
| `host/dpdk_slot_transmission` | the **bridge** between network card and shared memory (ready-made program) |
| `host/apps/` | **producer and consumer with source code**, to be changed for your application |
| `host/stream.cfg` | settings of a run |
| `host/setup_host.sh` | network card settings and hugepages, after every restart |
| `host/run_stream.sh` | checks the computer and starts everything |
| `analysis/` | MATLAB/Octave: make a DL waveform, read a recording |
| `examples/data/` | one slot of a 5G signal for 1 channel, ready to send |

**Contents:** [How the radio works](#how-the-radio-works) · [A: Hardware](#part-a-hardware) · [B: Set up the computer](#part-b-set-up-the-computer) ·
[C: Program the board](#part-c-program-the-board) · [D: Run](#part-d-run) · [Connect your own application](#connect-your-own-application) ·
[Troubleshooting](#troubleshooting) · [Known limits](#known-limits-of-this-release) · [Vivado board files](#optional-board-files-for-vivado)

For a first run, get the files and work through parts A to D in order:
```bash
sudo apt install git
git clone https://github.com/ucsdwcsng-iitm/RadioStream_Bundle.git
cd RadioStream_Bundle
```

| Word | Meaning here |
|---|---|
| DL, UL | downlink: from the computer to the antenna; uplink: from the antenna to the computer |
| channel | one transmitter or receiver with its own samples |
| carrier | the radio frequency in the middle of your signal |
| DPDK | software that lets the bridge talk to the network card directly, without the operating system |

---

## How the radio works

**Sampling.** The converters on the board run at 4915.2 MS/s, directly at radio frequency; there is no analog mixer.

- **Receiving (UL):** a digital mixer in the RFSoC shifts the wanted carrier (`nco_ul`) to 0 Hz. The result is a complex signal with two
  parts, I and Q. It is then filtered and reduced by a factor of 40: 4915.2 / 40 = **122.88 million complex samples per second** (MS/s) per channel.
- **Transmitting (DL):** the same steps the other way round: your 122.88 MS/s are raised by 40 and shifted to the carrier (`nco_dl`).

**Bandwidth.** 122.88 MS/s can represent 122.88 MHz around the carrier, from -61.44 to +61.44 MHz. The filters of the converters pass about 80% of it
undisturbed, so use about **98 MHz**. That fits a 5G channel of 100 MHz, which is why this version is called "100 MHz". A tone at +10 MHz in your samples
appears 10 MHz above the carrier.

**Carrier.** Enter it in MHz in `stream.cfg`, up to 4915 MHz: `nco_ul` for receiving and `nco_dl` for sending. All receivers share one carrier, and so do both
transmitters. To place channels at different frequencies, shift them in your own samples, inside the 98 MHz. The carrier stays the same
during a run. The bridge sets the mixers so that your spectrum is the right way round in both directions; this
was measured on the board at 500 and 3650 MHz. For a signal of full bandwidth, keep
the carrier at least 60 MHz away from 0, from 2457.6 and from 4915.2 MHz: near these values the signal overlaps with its own mirror image. So **2450 MHz, for
example, can not be used with the full bandwidth**; 2395 MHz can.

**Nyquist zone.** Half the converter rate, 2457.6 MHz, separates two zones, and the converters have to know in which one the carrier lies. This is chosen
automatically: `run_stream.sh` sends the carriers to a small helper on the board, which sets the converters. From the first run on, the FPGA keeps the control
of the mixers. If the next run needs another zone, the helper therefore loads the bitstream again by itself: the start then takes about 20 seconds longer.

**Slots and frames.** The FPGA divides time into **slots of 0.5 ms**. 20 slots are a **frame** of 10 ms, and frames are counted from 0 to 1023, so every
slot has an exact address such as "frame 17, slot 5". This is the timing of 5G NR with 30 kHz subcarrier spacing. The **schedule** says what
happens in each of the 20 slots: send (**DL**, computer to antenna), receive (**UL**, antenna to computer), both, or nothing.

![Frame, slot and samples](docs/img/frame.svg)

| | 1 channel | 2 channels | 4 channels |
|---|---|---|---|
| Samples per slot | 61,440 | 122,880 | 245,760 |
| Bytes per slot (4 bytes per sample) | 245,760 | 491,520 | 983,040 |
| Data rate with a slot every 0.5 ms, per direction | 3.9 Gb/s | 7.9 Gb/s | 15.7 Gb/s |

**The FPGA keeps the time, not the computer.** At the start of every slot it sends a *tick* to the computer. The computer answers two slots ahead:
"receive in slot n+2", or the samples to send in slot n+2. The FPGA stores them in its own memory and starts the slot exactly on time.
So short delays in the computer do not move the signal on the air. Samples that come too late are dropped as a whole slot.

---

## Part A: Hardware

| Item | Specification | Example |
|---|---|---|
| RFSoC board | RFSoC 4x2 | |
| Computer | x86-64, Linux, at least 8 processor cores | tested: Ubuntu 22.04, Xeon Gold 6142 |
| Network card | 100G, NVIDIA/Mellanox **ConnectX-5** (tested; newer ConnectX cards should work, but were not tested) | [NVIDIA ConnectX-5 (user manual, with the card models)](https://docs.nvidia.com/networking/display/connectx5en) |
| Transceivers | 2 x 100GBASE QSFP28, the same type at both ends | [NVIDIA transceivers and cables](https://www.nvidia.com/en-us/networking/interconnect/) |
| Cable | between the two transceivers | [NVIDIA transceivers and cables](https://www.nvidia.com/en-us/networking/interconnect/) |

Connect the QSFP port of the board to the network card. The channels are fixed to these connectors:

| Channel | Receive (UL) | Transmit (DL) |
|---|---|---|
| 0 | ADC_B | DAC_A |
| 1 | ADC_A | DAC_B |
| 2 | ADC_C | none |
| 3 | ADC_D | none |

`layers_ul` (1, 2 or 4) and `layers_dl` (1 or 2) in `stream.cfg` say how many channels are used, always starting with channel 0. They can be different, for example
4 receivers and 2 transmitters.

---

## Part B: Set up the computer

**Values of your computer and board.** The first section of `host/stream.cfg` comes empty, because these values differ from system to system. Fill it in
while you go through parts B and C:

| Name in `stream.cfg` | What to write | Where to find it |
|---|---|---|
| `pcie_addr` | address of your network card | B2 |
| `bridge_core`, `producer_core`, `sender_core`, `consumer_core` | four cores you reserved | B3 |
| `board_addr` | address on the board's display | C, step 2 |
| `board_user`, `board_password` | login of your board, if it is not the PYNQ default | C, step 3 |

The scripts stop and say which value is missing or does not fit your computer: a card that is not there or not a ConnectX, a core that does not exist, is not reserved,
is used twice or belongs to the other processor, a board that does not answer, or RS-FEC that differs between board and card.

### B1. Packages (once)

Ubuntu 22.04 or newer (the bridge needs glibc 2.34). DPDK does not have to be installed: it is part of the bridge.
```bash
sudo apt install gcc make ethtool pciutils libnuma1 ibverbs-providers
```
For C++ programs of your own also `g++`. These Ubuntu packages are enough; the NVIDIA driver package MLNX_OFED is not needed. The driver of the network card
is part of Ubuntu, and `ibverbs-providers` brings the two libraries the bridge uses to reach the card (`libibverbs`, `libmlx5`).

Tested with:

| | Version |
|---|---|
| Ubuntu | 22.04.5 LTS, kernel 5.15.0-204-generic |
| glibc | 2.35 |
| DPDK | 21.11.9, inside the bridge |
| gcc, make | 11.4.0, 4.3 |
| ethtool | 5.16 |
| Network card driver | `mlx5_core` of Ubuntu |
| Network card libraries | `libibverbs`, `libmlx5` from MLNX_OFED 24.10-2.1.8.0, which was installed on the test computer. Those of Ubuntu's `ibverbs-providers` contain every function the bridge uses, but were not run yet |
| Network card firmware | ConnectX-5 Ex, 16.35.4506 |

### B2. Find the network card (once)

```bash
lspci | grep -i mellanox                        # e.g. 65:00.0 Ethernet controller: Mellanox ConnectX-5
ls /sys/bus/pci/devices/0000:65:00.0/net        # the name of the interface, e.g. ens1f0np0
cat /sys/bus/pci/devices/0000:65:00.0/{current_link_speed,current_link_width}      # should be 8.0 GT/s or more, 16
```
`65:00.0` and `ens1f0np0` are examples: **replace them with what `lspci` and `ls` show on your computer** in the commands you type (here and below). The scripts need no
change: they take the card from `pcie_addr`.
Write the address with `0000:` in front into `host/stream.cfg`, for example `pcie_addr = 0000:65:00.0`. A card with two ports has two addresses (`65:00.0` and
`65:00.1`); take the port that is connected to the board.

**Leave the card with its normal driver `mlx5_core`.** Many DPDK guides bind the card to `vfio-pci`; that is wrong for ConnectX cards.

### B3. Reserve processor cores (once, then restart)

The bridge, the producer and the consumer each need a processor core that Linux uses for nothing else. Otherwise they are interrupted now and then, and
slots come late. The four cores in `stream.cfg` (empty at first; the numbers below are only an example):

| Core | Used by | Name in `stream.cfg` |
|---|---|---|
| 4 | bridge: talks to the network card without pause (always 100% busy, that is normal) | `bridge_core` |
| 5 | producer | `producer_core` |
| 6 | bridge, second part: hands UL slots to the shared memory | `sender_core` |
| 7 | consumer | `consumer_core` |

Choose four free cores of your computer; 4 to 7 below is an example. **Write the four numbers into `stream.cfg`** (`bridge_core` and the three others), and use the same ones in
`isolcpus` and `rcu_nocbs`:

1. Open `/etc/default/grub` and add this to the text inside `GRUB_CMDLINE_LINUX_DEFAULT="..."`:
   ```
   isolcpus=4-7 rcu_nocbs=4-7 processor.max_cstate=1 intel_idle.max_cstate=0
   ```
   `isolcpus` keeps other programs away from the cores, `rcu_nocbs` moves housekeeping work of the kernel to other cores, and the last two
   keep the cores from falling asleep (`intel_idle` only on Intel processors).
2. ```bash
   sudo update-grub && sudo reboot
   ```
3. Check after the restart:
   ```bash
   cat /sys/devices/system/cpu/isolated         # must show your four cores, e.g. 4-7
   ```

- **Hyper-threading:** every core then has a partner that shares its hardware, for example 4 and 20. Leave the partners free as well, or add them to
  the list. `lscpu -e` shows which belong together (same number in the column CORE).
- **Several processors:** take cores of the processor that the network card is connected to. `cat /sys/bus/pci/devices/0000:65:00.0/numa_node` shows its
  number, `lscpu | grep NUMA` the cores that belong to it.
- The test computer uses some more kernel settings for low delay (`idle=poll`, `nmi_watchdog=0`, `mitigations=off` and others). The list above was not tested alone;
  if slots come late now and then, try these as well. `mitigations=off` switches off protection against attacks, so only use it on a computer for the lab.

### B4. Network card settings and hugepages (after every restart)

```bash
sudo host/setup_host.sh
```
Nothing to change in the script: it finds the interface from `pcie_addr` in `stream.cfg`, and stops with a message if that is empty or wrong.

The table shows what it does, only for doing it by hand. There, replace `ens1f0np0` with your interface (B2):

| Setting | Command | Why |
|---|---|---|
| Jumbo frames | `sudo ip link set ens1f0np0 mtu 9000` | one packet carries 8 KB of samples |
| Interface on | `sudo ip link set ens1f0np0 up` | |
| RS-FEC | `sudo ethtool --set-fec ens1f0np0 encoding rs` | corrects transmission errors; **must be the same on the board**, otherwise there is no link |
| Hugepages | `echo 1024 \| sudo tee /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages` | 2 GB of memory for the packets |

Leave all other settings of the card as they are. It needs no IP address. The script prints the result at the end; to check it yourself (your interface again):
```bash
ethtool --show-fec ens1f0np0                    # Configured: RS. Active shows RS only when the link is up
cat /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages              # 1024
```

---

## Part C: Program the board

<p align="center">
  <img src="fpga/img/rfsoc4x2_board_setup.png" alt="RFSoC 4x2 board: SD card, boot switch, power, USB, QSFP and the RF connectors" width="480">
</p>

1. Insert the micro-SD card with the standard PYNQ image **(1)**, set the boot switch to SD **(2)**, connect power and USB **(3)** and switch on **(4)**.
2. Write the address on the board's display into `host/stream.cfg`, for example `board_addr = 192.168.1.50` (an example: use yours). The computer must reach the board over the normal network, or over
   USB; then the address is `192.168.3.1`.
3. Check the login in the same file. `board_user` and `board_password` are the defaults of the PYNQ image. **If your board has another login, change them there.**
   The password is then readable in this file, so do not publish or commit it. If you prefer not to store it, leave `board_password` empty: the script asks for it.
4. Program the board:
   ```bash
   host/program_board.sh
   ```
   It copies the bitstream and `fpga/program_fpga.py` to the board and starts them. This takes about half a minute, and the output must contain
   `FPGA programmed, CMAC started`. At the end it checks the link. RS-FEC is switched on, as by `setup_host.sh`; the script stops if the network card is set
   differently. For RS-FEC off: `sudo host/setup_host.sh --fec off` and `host/program_board.sh --no-fec`.

**Program the board again after every power-on,** and whenever DL looks shifted in time. It resets the radio. A helper for the Nyquist zones stays active on the board until it is
switched off; `run_stream.sh` talks to it without a login.

**Backup without the script:** copy `fpga/board_setup.ipynb`, `fpga/program_fpga.py` and `fpga/bitstreams` into one folder on the board, open `http://<address>/lab` and run the cell of the notebook.

More about the board: [RFSoC 4x2 getting started](https://www.rfsoc-pynq.io/rfsoc_4x2_getting_started.html).

---

## Part D: Run

1. **Settings:** `host/stream.cfg`. The most important ones:

   | Name | Meaning |
   |---|---|
   | `layers_ul`, `layers_dl` | number of receivers (1, 2 or 4) and of transmitters (1 or 2) |
   | `schedule` | 20 letters for the 20 slots of a frame: `D` send, `U` receive, `B` both, `-` nothing. Example: `DDDDDDDDDDUUUUUUUU--` |
   | `nco_ul`, `nco_dl` | carrier in MHz for receiving and for sending, from 0 to below 4915.2; see [How the radio works](#how-the-radio-works) |
   | `num_slots` | length of the run; 2000 slots are one second; 0 = until Ctrl+C |
   | `dl_input` | `tone` (10 MHz test tone), a text file with one slot of samples, which is repeated (`../examples/data/5g_100MHz_1_channel.txt` for 1 channel), or `own` for your own source |
   | `slots_to_save`, `ul_output` | how many UL slots are recorded, and where |

   At the end of the file is a list of **fixed values**: sampling rate, decimation, slot length, the 200 us deadline for DL samples, the 50 UL slots left out at the
   start. They belong to the bitstream and the tested setup, are only there for information, and can not be changed.

2. **Start:**
   ```bash
   cd host
   sudo ./run_stream.sh --check      # check the computer and show what would happen (programs that are missing are built)
   sudo ./run_stream.sh
   ```
   File names are relative to the folder `host`. The script tells you what to fix if something is missing. The radio starts at the next frame 0, after up to
   15 seconds.
   `apps/rs_status` shows live what passes through.

3. **Read the recording** (MATLAB or Octave):
   ```matlab
   cd analysis
   iq = read_captured_samples('../host/ul_slot_data.bin', 1);    % file, number of channels; iq(k,:) is channel k-1
   plot(real(iq(1,:)));
   ```
   The second argument must be `layers_ul` of the run. The script stops with an error if it does not fit the file (`sink_file` writes `ul_slot_data.bin.info` next to it).

**Your own waveform:** `generate_tx_tone.m` shows how to write a DL file: one slot, one 32-bit hex word per sample (`QQQQIIII`), 61440 samples per
channel, the channels taking turns every two samples. For example a 10 MHz tone for 1 channel, in MATLAB or Octave:
```matlab
cd analysis
generate_tx_tone('tx_tone_10MHz.txt', 10e6, 1);      % file, tone frequency in Hz, number of channels
```
Then set `dl_input = ../analysis/tx_tone_10MHz.txt` in `stream.cfg`.

**To see the test tone,** connect DAC_A to ADC_B with a cable and an attenuator (the [board manual](https://www.realdigital.org/hardware/rfsoc-4x2) gives the highest level the inputs stand).
With the settings as shipped (`nco_ul` = `nco_dl`, all slots `B`) the spectrum then shows one line at +10 MHz. With other carriers, or slots that are only `D` or
only `U`, the receivers do not see the tone. Without a cable the recording contains only noise and a very weak leakage of the tone.

> With the settings as shipped, the board transmits a tone at 510 MHz on DAC_A. Connect an antenna only if you are allowed to transmit on that frequency.

**What is normal:** the first 50 UL slots are not delivered (the receivers settle), and the first DL slot stays empty.

**Memory:** the recording is kept in memory until the end: 246 KB per slot and channel, so 4 channels need about 2 GB per second.

---

## Connect your own application

### How it is built

| Program | Task | Change it? |
|---|---|---|
| **bridge** (`dpdk_slot_transmission`) | follows the ticks of the FPGA, sends DL slots and receives UL slots over the network card | no, ready-made |
| **producer** | asks your **source** for the samples of every DL slot and puts them into the shared memory | only the source |
| **consumer** | takes every UL slot from the shared memory and gives it to your **sink** | only the sink |

The three programs are separate, so that a slow or crashing application can not disturb the radio. They exchange whole slots through shared memory, which
was 2 to 4 times faster than a socket in our tests. Each of them can be stopped and started again while the others run.

You write **one function** for each direction you need. Timing, shared memory, restarts and late data are handled in `rs_client.c`.

### Send your own samples (DL)

1. Open `host/apps/my_source.c` and fill in `fill_slot()`. It is called once for every DL slot:
   ```c
   int fill_slot(int16_t *iq, size_t samples, const rs_slot_info *info)
   {
       for (size_t k = 0; k < samples / info->channels; k++) {          /* 61440 samples per channel */
           size_t i = 2 * rs_sample(info->channels, 0, k);              /* channel 0, sample k */
           iq[i]     = my_i(k);                                         /* I, full scale is 16384 */
           iq[i + 1] = my_q(k);                                         /* Q */
       }                                                                /* ... the same for channel 1 */
       return 0;                    /* 0: send the slot   1: send nothing in this slot   -1: stop the program */
   }
   ```
   `info->frame` and `info->slot` say when the slot is on the air. Open files, sockets or devices in `source_init()`, close them in `source_exit()`.
   The buffer contains old samples, so write all channels, or set unused ones to 0.
2. Build it: `make -C host/apps producer SOURCE=my_source`
3. Set `dl_input = own` in `stream.cfg` and start as usual with `run_stream.sh`. If you write a file name there instead, it is passed to
   `source_init()` as `argv[1]`.

![Timing of a DL slot](docs/img/dl_timing.svg)

On average, `fill_slot()` must be faster than the DL slots follow each other: 0.5 ms if every slot is DL. A single call may take longer, up to about 1.5 ms.
If your samples come too late, **that slot stays empty**. They are not sent in a later slot (one exception: see [known limits](#known-limits-of-this-release)), and UL is not affected. The producer prints how many slots were in time, too late or skipped.

### Use the received samples (UL)

1. Open `host/apps/my_sink.c` and fill in `on_slot()`. It is called once for every UL slot, in order:
   ```c
   int on_slot(const int16_t *iq, size_t samples, const rs_slot_info *info)
   {
       /* iq[2 * rs_sample(info->channels, c, k)] is I of sample k on channel c, the next value is Q */
       return 0;                    /* 0: go on   -1: stop the program */
   }
   ```
2. Build it: `make -C host/apps consumer SINK=my_sink`
3. Start as usual. `ul_output` and `slots_to_save` are passed to `sink_init()` as `argv[1]` and `argv[2]`.

The samples are valid only until you return. Return within the time of a slot on average; about 8 ms of delay are buffered. For slow work, such as a disk or
a plot, copy the samples and let another thread do it. If you are too slow for longer, whole slots are missing:

| Field | Meaning |
|---|---|
| `info->frame`, `info->slot` | when the samples were received |
| `info->skipped` | scheduled UL slots that are missing just before this one |
| `info->lost_packets` | network packets lost in this slot; their samples are zeros |

### Ready-made examples

| Example | What it does | Arguments |
|---|---|---|
| `source_file` | repeats one slot from a text file | file |
| `source_tone` | test tone on all channels | MHz, amplitude 0 to 1 |
| `sink_file` | records the first slots | file, number of slots |
| `sink_count` | only counts, to test the speed | |
| `sink_udp` | streams every n-th slot to another program, also on another computer or in Python | address, port, n |

With your own arguments, start the programs yourself, each in its own terminal, from the folder `host`. **Use your own cores and `pcie_addr` from `stream.cfg`** in place of
7, 5, 4 and `0000:65:00.0`:

```bash
cd apps && make && make consumer SINK=sink_udp && cd ..
taskset -c 7 apps/consumer 127.0.0.1 5005 10                        # terminal 1
taskset -c 5 apps/producer ../examples/data/5g_100MHz_1_channel.txt # terminal 2
sudo ./dpdk_slot_transmission -l 4 -a 0000:65:00.0 --proc-type=primary --file-prefix=radiostream      # terminal 3
```

Started by hand, nothing sets the Nyquist zones: the board keeps those of the last `run_stream.sh` run, or zone 1 after programming. For a carrier above
2457.6 MHz, run `sudo ./run_stream.sh` with the same carriers once before.

`run_stream.sh` starts what is built as `apps/producer` and `apps/consumer`. After such a test, build the recorder again with `make consumer`, and your own
source, if you had one, with `make producer SOURCE=my_source`.

### A program with its own main loop

Call the functions of `rs_client.h` directly. `rs_client.c` has to be compiled as C, also for a C++ program:

```bash
gcc -O3 -c rs_client.c && g++ -O3 my_program.cpp rs_client.o -lrt -o my_program
```

```c
rs_dl *d = rs_dl_open(channels, 1);                         rs_ul *u = rs_ul_open(channels, 1);
int16_t *tx = rs_dl_get(d, &info, 200);  /* ... */          const int16_t *rx = rs_ul_get(u, &info, 200);  /* ... */
if (!rs_dl_submit(d)) { /* too late */ }                    rs_ul_release(u);
```

`rs_dl_open()` and `rs_ul_open()` return NULL if something is wrong and print the reason. `rs_dl_get()` and `rs_ul_get()` return NULL if there is no slot within the
given time (here 200 ms), for example because the bridge is not running: just call them again.

One producer and one consumer can run at a time; a second one is refused.

---

## Troubleshooting

| Problem | What to do |
|---|---|
| `program_board.sh`: "Permission denied" | `board_user` and `board_password` in `stream.cfg` must be the login of your board |
| No link | Is the board programmed? Error correction must be the same on both sides: `program_board.sh` and `setup_host.sh` both switch RS-FEC on |
| UL packets lost, slots late or missing | Keep the computer free of other heavy work during a run, also on other cores. Check `mtu 9000` and the isolated cores. For long runs, switch off automatic updates and similar services |
| DL shifted in time | Stop the programs and run `program_board.sh` again. A lost DL packet can cause it |
| "another producer is already running" | Only one producer and one consumer can run at a time |
| `UL shm: open: Permission denied` or `DL shm: open: Permission denied` | a program was started by another user before. Stop all programs, then `sudo rm /dev/shm/rs_ul_shm /dev/shm/rs_dl_shm` |
| Recording looks like noise | The number of channels in the MATLAB script must be `layers_ul` of `stream.cfg`. Is something connected to the right receiver (part A)? |
| "the board ... does not set the Nyquist zones" | Was the board programmed since it was switched on? Is `board_addr` the address on the display? Can the computer reach it (`ping`)? The helper writes to `/tmp/radiostream_zones.log` on the board |
| Spectrum mirrored | leave `ny_zone` in the MATLAB scripts at 1 |

## Known limits of this release

- One carrier for all receivers and one for both transmitters, the same during the whole run. Own carriers for each converter, or another carrier in every slot, are
  not possible with this bitstream.
- If the computer stops for a moment while it sends a DL slot, that slot and up to a few after it stay empty or are cut. After that the timing is right again by itself. If it
  stops for more than 10 ms, one or two DL slots can be sent one frame late.
- The receivers are in two groups in the RFSoC, channels 0/1 and 2/3. The phase between the two groups is not aligned and can change when the board is programmed.
- Signal quality (noise, distortion, level over frequency) has not been measured.
- Only ConnectX cards are supported.

## Optional: board files for Vivado

**Not needed to use this repository.** Only if you want to make your own designs for the RFSoC 4x2 in Vivado: the board is made by RealDigital, and Vivado does
not know it until its board files are in the Vivado folder. Nothing is installed: you only download a zip file and unpack it.

1. Download **"RFSoC Board Files"** from the [RealDigital page of the RFSoC 4x2](https://www.realdigital.org/hardware/rfsoc-4x2), and unpack them into the folder
   `data/boards/board_files` of your Vivado installation (here version 2024.2 in `/opt/Xilinx`):
   ```bash
   curl -fLo /tmp/rfsoc4x2_board_files.zip https://www.realdigital.org/downloads/9d2af32116d5420d25da904f6a06bb1f.zip
   B=/opt/Xilinx/Vivado/2024.2/data/boards/board_files
   sudo mkdir -p $B
   sudo unzip /tmp/rfsoc4x2_board_files.zip -d $B
   sudo chmod -R a+rX $B
   ```
2. The result must be `$B/rfsoc4x2/1.0/board.xml`, not one folder deeper.
3. Restart Vivado and type in its Tcl console: `get_board_parts *rfsoc4x2*`. It must print `realdigital.org:rfsoc4x2:part0:1.0`.

## Licence

[MIT](LICENSE). Parts by others: [THIRD_PARTY.md](THIRD_PARTY.md). Data sheets are not included: [fpga/Resources/DATASHEETS.md](fpga/Resources/DATASHEETS.md).
