# 05 · Troubleshooting

Known issues and gotchas — seeded from real debugging history. Expand as you hit
new ones.

## Packet drops during streaming
Packet loss has historically appeared on the uplink (ADC→host) path. What fixed it,
now baked into the shipped bitstreams:
- **RS-FEC mismatch** — the FPGA CMAC has RS-FEC enabled; the initial-packet-drop
  went away once the **Mellanox NIC was also set to RS-FEC**. If you see the first
  PDU of each slot dropped, check NIC FEC first.
- **Uniform Ethernet frame size** — all UL frames are unified to `(128+1)×64 B`, and
  the slot-tick is padded by `128×64 B` so every frame looks identical to the NIC.
  (These are fixed in the bitstream; listed here so the behavior isn't surprising.)
- **Jumbo frames** — the datapath uses jumbo frames; make sure the NIC MTU is raised
  to match (see `docs/02`), or large frames are dropped.

## System-specific reception issues
Downlink reception has behaved differently across host systems in the past. If TX
works but RX doesn't on your machine, suspect:
- **NIC RS-FEC / offload settings** — the most common culprit (see above)
- NIC MTU not raised for jumbo frames
- hugepage or core-isolation config (see `docs/02`)

## DPDK won't start
- `No free hugepages` → re-check step 3 in [02_server_setup.md](02_server_setup.md).
- `Cannot find device` → NIC not bound to `vfio-pci`; re-run `dpdk-devbind.py`.
- Wrong PCIe address in `-a` → confirm with `dpdk-devbind.py --status`.

## Bitstream flashes but nothing streams
- Confirm the design is actually programmed (DONE / heartbeat — see `docs/03`).
- Check the link is up at the expected speed (`ethtool`).
- Verify clocking/reference for multi-channel coherency (`docs/01`).

## MIMO phase incoherency
<!-- TODO: reference-clock / capture-alignment requirement; see
     analysis/benchmark/adc_phase_choherency.m -->

## Timing / slot jitter
See `analysis/benchmark/slot_jitter_analysis.m` for measuring slot-tick jitter.
<!-- TODO: expected jitter bound and what to do if exceeded -->
