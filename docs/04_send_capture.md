# 04 · Send & Capture Samples

The core workflow: play a waveform out the DACs, capture the ADCs, analyze.
All three host binaries live in [`../host/dpdk/`](../host/dpdk/) and share one
config file, **`stream.cfg`** — see [host/dpdk/README.md](../host/dpdk/README.md).

## 0. Configure the run

Edit `host/dpdk/stream.cfg`:

```ini
layers        = 1                    # 1,2,4,8
bandwidth     = 100                  # 100|200|400 MHz
num_slots     = 1000                 # slots to transmit
slots_to_save = 2                    # UL slots to capture
dl_input      = single_layer_5g.txt  # file to SEND from
ul_output     = ul_slot_data.bin     # file to SAVE captured samples to
```

> ⚠️ **`layers` and `bandwidth` must match the bitstream loaded on the FPGA**
> (`fpga/board_setup.ipynb`, `BW` = 100/200/400 MHz). The binaries print their
> active values on startup — verify against the board.

A ready-made single-layer / 100 MHz waveform is in
[`../examples/data/`](../examples/data/). Generate your own DL waveform with your
own tooling (the file is interleaved hex IQ samples, one per line).

## 1. Run the datapath (one terminal)

```bash
cd host/dpdk
sudo ./run_stream.sh          # starts consumer + producer + DPDK sender together
```

The DPDK sender self-stops after `num_slots`; the consumer then writes `ul_output`
(e.g. `ul_slot_data.bin`) once it has captured `slots_to_save` slots. Ctrl-C stops
early and cleans up. To drive the three programs by hand instead, see the
three-terminal recipe in [host/dpdk/README.md](../host/dpdk/README.md).

## 2. Read the capture (MATLAB)

Use the basic reader — it loads `ul_output` into per-layer complex IQ, keyed on the
number of layers and the Nyquist zone. It needs only base MATLAB (no toolboxes; also
runs in Octave). Bring your own downstream processing.

```matlab
cd analysis
% args: file, num_layers (1/2/4/8), ny_zone (1/2) — MUST match stream.cfg + the bitstream
iq = read_captured_samples('../host/dpdk/ul_slot_data.bin', 1, 2);

plot(real(iq(1,:)));                                  % layer 1, real part
% phase offset between layer 1 and 2 (multi-layer captures):
% phi12 = rad2deg(angle(sum(iq(1,:) .* conj(iq(2,:)))));
```

`iq` is `[num_layers x N]` — row `k` is layer `k`.

## Multi-channel / MIMO notes
Set `layers` in `stream.cfg` (all three binaries read it), load the matching
bitstream, and pass the same `num_layers` to `read_captured_samples`.
<!-- TODO: channel ordering, phase-coherency / reference-clock requirement. -->

→ Trouble? [05_troubleshooting.md](05_troubleshooting.md)
