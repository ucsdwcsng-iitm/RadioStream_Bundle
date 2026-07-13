# 03 · Program the FPGA

The FPGA ships as **compiled bitstreams only** — no Vivado or HDL source is needed
(or included). Just flash the `.bit` that matches your bandwidth.

## Prebuilt bitstreams

Each folder holds the gzipped bitstream and its matching `.hwh` (keep them together —
PYNQ needs the `.hwh` beside the `.bit`):

| Bandwidth | File |
|-----------|------|
| 100 MHz | `fpga/bitstreams/100MHz/eth_project_wrapper.bit.gz` |
| 200 MHz | `fpga/bitstreams/200MHz/eth_project_wrapper.bit.gz` |
| 400 MHz | `fpga/bitstreams/400MHz/eth_project_wrapper.bit.gz` |

> Bitstreams are **gzipped** (34 MB → ~4.6 MB each). Decompress before flashing:
> ```bash
> gunzip -k fpga/bitstreams/200MHz/eth_project_wrapper.bit.gz   # -k keeps the .gz
> ```
> (The 34 MB size is fixed by the RFSoC XCZU48DR device, not the design.)

## Flashing (PYNQ / Jupyter — recommended)

Loading and CMAC bring-up are done from the board's Jupyter, using the
**[`board_setup.ipynb`](../fpga/board_setup.ipynb)** notebook in this bundle.

1. Boot the RFSoC 4x2 into its PYNQ image and open `http://<board_ip>/lab`.
2. Ensure the **`rfsoc_qsfp_offload`** package is installed on the board (the
   overlay class comes from `rfsoc_qsfp_offload.overlay`).
3. Copy `fpga/board_setup.ipynb` and the `fpga/bitstreams/` folder onto the board.
4. Open the notebook, set `BW`, and run all cells. It decompresses the bitstream,
   loads the overlay, enables RS-FEC + starts the CMAC, and configures the RFDC.

The core of it:
```python
from rfsoc_qsfp_offload.overlay import Overlay
ol = Overlay("eth_project_wrapper.bit", ignore_version=True)   # .hwh beside it
ol.cmac_usplus_0.mmio.write(0x107C, 0x3)   # RS-FEC enable (rx+tx)
ol.cmac_usplus_0.mmio.write(0x1000, 0x7)   # RS-FEC indication/correction
ol.cmac_usplus_0.start()                    # start the 100G CMAC
```

## Verify it's programmed

- `ol.is_loaded()` returns `True`.
- After `cmac_usplus_0.start()`, the QSFP link to the host comes up (check the host
  NIC: `ethtool ethX | grep -i 'link detected'`).

> **Note:** these bitstreams have **RS-FEC enabled** on the CMAC. The host NIC must
> match (RS-FEC + jumbo frames — see [02_server_setup.md](02_server_setup.md)), or
> the link won't align.

→ Next: [04_send_capture.md](04_send_capture.md)
