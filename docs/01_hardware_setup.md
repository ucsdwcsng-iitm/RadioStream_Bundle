# 01 · Hardware Setup

What you need physically connected before any software runs.

## Bill of materials

| Item | Spec | Notes |
|------|------|-------|
| RFSoC board | RFSoC 4x2 (Gen3, XCZU48DR) | The target |
| Host server | x86-64, Linux | Runs the DPDK/socket streaming |
| Host NIC | Mellanox (ConnectX) <!-- TODO: confirm exact model, e.g. CX5/CX6 --> | DPDK-supported; **RS-FEC must be enabled** to match the FPGA; PCIe addr used below |
| Ethernet cabling | <!-- TODO: SFP+/QSFP, DAC cable or fiber, speed --> | RFSoC ↔ host link |
| Clocking / reference | <!-- TODO: on-board LMK vs external 10 MHz ref --> | Needed for multi-channel phase coherency |
| Power / JTAG-USB | USB-JTAG or SD card | For programming the FPGA |

## Connections

<!-- TODO: describe the physical topology. Which RFSoC port → which host NIC port.
     Include the NIC PCIe address (used everywhere as -a 0000:65:00.0 in the DPDK cmds). -->

```
[ RFSoC 4x2 ] --- <cable> --- [ host NIC port, PCIe 0000:65:00.0 ]
```

## RF connections (DAC/ADC)

<!-- TODO: which DAC tile/channel → which SMA, loopback vs antenna, attenuation.
     For MIMO note the channel ordering the analysis scripts expect. -->

## Verify the link before moving on

```bash
# NIC visible on PCIe:
lspci | grep -i eth
# Link up at expected speed (replace ethX):
ethtool ethX | grep -E 'Speed|Link detected'
```

→ Next: [02_server_setup.md](02_server_setup.md)
