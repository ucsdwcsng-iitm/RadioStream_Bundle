# 02 · Server Setup (x86 host)

Get the host ready to stream. The datapath uses **DPDK**, so most of the setup below
is about DPDK (hugepages, NIC binding, RS-FEC/jumbo frames).

## 1. OS & toolchain

- Linux <!-- TODO: distro + kernel version you validated on -->
- MATLAB or Octave for reading captures (`analysis/read_captured_samples.m`, no toolboxes)

## 2. Install DPDK

<!-- TODO: pin the DPDK version you built against. -->

```bash
# Package-manager route (if new enough):
sudo apt install dpdk dpdk-dev            # Debian/Ubuntu
pkg-config --modversion libdpdk           # confirm it's found
```

## 3. Hugepages

```bash
# Reserve hugepages (adjust count to your RAM):
echo 1024 | sudo tee /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages
grep Huge /proc/meminfo
```
<!-- TODO: confirm the count/size you use in practice. -->

## 4. Bind the NIC to a DPDK driver

```bash
# Find the NIC's PCIe address (matches -a in the run commands):
dpdk-devbind.py --status
# Bind it (driver: vfio-pci or igb_uio):
sudo dpdk-devbind.py --bind=vfio-pci 0000:65:00.0    # <-- TODO: your PCIe addr
```

## 5. The streaming binaries

The three programs in `host/dpdk/` (`dpdk_slot_transmission`, `producer_dpdk`,
`consumer_dpdk`) ship **precompiled** — you don't build anything. They require a
**DPDK 24.11** runtime (see [00_dependencies.md](00_dependencies.md)); rebuild only
if your DPDK differs.

## 6. NIC config: jumbo frames + RS-FEC

The FPGA datapath uses **jumbo frames** and **RS-FEC**, so the NIC must match or the
link won't come up / large frames drop:

```bash
sudo ip link set ethX mtu 9000                 # jumbo frames
sudo ethtool --set-fec ethX encoding rs        # RS-FEC (Mellanox/ConnectX)
sudo ethtool --show-fec ethX                    # verify
```
<!-- TODO: confirm exact MTU value and FEC command for your NIC. -->

## 7. CPU isolation (recommended for jitter)

<!-- TODO: which cores you isolate; the sender pins with `taskset -c 5`. -->
The DPDK sender is run pinned to a core, e.g. `sudo taskset -c 5 ./dpdk_slot_transmission ...`.

→ Next: [03_program_fpga.md](03_program_fpga.md)
