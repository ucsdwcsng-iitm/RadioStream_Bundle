"""Programs the RFSoC 4x2 with RadioStream and starts the 100G link. Run on the board as root. The .bit (or .bit.gz) and
.hwh file must be in the same folder as this script, or in bitstreams/100MHz below it:
    python3 program_fpga.py            RS-FEC off        python3 program_fpga.py --fec      RS-FEC on (must be the same on the network card)
--carriers <UL MHz> <DL MHz> sets the Nyquist zones for these carriers at once (without it: zone 1). Options can also stand in a file options.txt
next to this script, for tools that start it without options.
Afterwards a small helper stays active on the board. It chooses the Nyquist zones of the converters: run_stream.sh sends it the carriers of
stream.cfg at every start (port 5010). Programming again replaces the helper; after a restart of the board, program again.
During the first run the FPGA logic takes over the control of the mixers and keeps it, so the zones can not be changed afterwards. If another zone
is needed then, the helper loads the bitstream again by itself, which takes about 20 seconds. With the same zone nothing is loaded."""
import gzip
import os
import shutil
import signal
import socketserver
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "eth_project_wrapper"
FOLDER = next((f for f in (HERE, os.path.join(HERE, "bitstreams", "100MHz")) if os.path.exists(os.path.join(f, NAME + ".hwh"))), HERE)
BIT = os.path.join(FOLDER, NAME + ".bit")
OPTIONS = sys.argv[1:]
if os.path.exists(os.path.join(HERE, "options.txt")):
    OPTIONS += open(os.path.join(HERE, "options.txt")).read().split()
PORT = 5010
PID_FILE = "/run/radiostream_zones.pid"
ADC = [(2, 0), (2, 1), (0, 1), (0, 0)]             # (tile, block) of channel 0 to 3: ADC B, A, C, D
DAC = [(2, 0), (0, 0)]                             # channel 0 and 1: DAC A, B


def zone(carrier):
    """Nyquist zone for a carrier in MHz: 1 below 2457.6 (half the converter rate), 2 above."""
    return 2 if carrier > 4915.2 / 2 else 1


def set_zones(rf, xrfdc, carrier_ul, carrier_dl):
    """Sets the Nyquist zone of all used ADCs and DACs for the carriers; returns the zones read back (UL, DL)."""
    ul, dl = zone(carrier_ul), zone(carrier_dl)
    for tile, block in ADC:
        adc = rf.adc_tiles[tile].blocks[block]
        adc.DitherEnable = 0
        adc.NyquistZone = ul
        adc.UpdateEvent(xrfdc.EVENT_MIXER)
    for tile, block in DAC:
        dac = rf.dac_tiles[tile].blocks[block]
        dac.NyquistZone = dl
        dac.UpdateEvent(xrfdc.EVENT_MIXER)
    return rf.adc_tiles[2].blocks[0].NyquistZone, rf.dac_tiles[2].blocks[0].NyquistZone


def start_carriers():
    """Carriers (UL, DL) in MHz from --carriers, or 500 and 500; stops with a message if they are not possible."""
    if "--carriers" not in OPTIONS:
        return 500.0, 500.0
    i = OPTIONS.index("--carriers")
    ul, dl = (float(c) for c in OPTIONS[i + 1:i + 3])
    if not (0 <= ul < 4915.2 and 0 <= dl < 4915.2):
        sys.exit("--carriers needs two values from 0 to below 4915.2 MHz")
    return ul, dl


def locked(rf):
    """True after a run: the converter registers can not be reached any more and read 0 (normally the factor is 40)."""
    return 0 in [rf.adc_tiles[t].blocks[b].DecimationFactor for t, b in ADC] + [rf.dac_tiles[t].blocks[b].InterpolationFactor for t, b in DAC]


def program(Overlay):
    """Loads the bitstream, switches RS-FEC on if --fec is given, and starts the 100G Ethernet core (CMAC)."""
    ol = Overlay(BIT, ignore_version=True)
    time.sleep(2)
    cmac = ol.cmac_usplus_0
    if "--fec" in OPTIONS:
        cmac.mmio.write(0x107C, 0x3)               # RS-FEC for sending and receiving
        cmac.mmio.write(0x1000, 0x7)               # correct errors and report them
    cmac.start()
    return ol


def helper(Overlay, xrfdc):
    """Waits for "carrier <UL MHz> <DL MHz>" and answers "zones <UL> <DL>", with a line "wait" before it if the bitstream is loaded again."""
    ol = Overlay(BIT, download=False, ignore_version=True)     # the design is loaded already: only connect to it
    now = {"ol": ol, "zones": tuple(zone(c) for c in start_carriers())}       # set by main()

    class Carriers(socketserver.StreamRequestHandler):
        timeout = 5

        def handle(self):
            """One request from run_stream.sh."""
            try:
                word = self.rfile.readline(100).decode("ascii").split()
                ul, dl = float(word[1]), float(word[2])
                if word[0] != "carrier" or not (0 <= ul < 4915.2 and 0 <= dl < 4915.2):
                    raise ValueError
            except Exception:
                self.wfile.write(b"error\n")
                return
            what = "set"
            if locked(now["ol"].usp_rf_data_converter_0):
                if now["zones"] == (zone(ul), zone(dl)):
                    what = "unchanged"
                else:
                    self.wfile.write(b"wait\n")
                    what = "set, bitstream loaded again"
                    now["zones"] = None
                    now["ol"] = program(Overlay)
            if what != "unchanged":
                now["zones"] = set_zones(now["ol"].usp_rf_data_converter_0, xrfdc, ul, dl)
            print(f"carriers {ul} and {dl} MHz: Nyquist zones UL, DL {now['zones']}, {what}", flush=True)
            self.wfile.write(b"zones %d %d\n" % now["zones"])

    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("", PORT), Carriers) as server:
        print("ready", flush=True)
        server.serve_forever()


def stop_old_helper():
    """Stops the helper of an earlier programming, if it still runs."""
    try:
        pid = int(open(PID_FILE).read())
        if b"program_fpga.py" in open(f"/proc/{pid}/cmdline", "rb").read():
            os.kill(pid, signal.SIGTERM)
            time.sleep(0.5)
    except (OSError, ValueError):
        pass


def main():
    """Unpacks and loads the bitstream, sets the zones, then starts the helper in the background."""
    import xrfdc
    from pynq import Overlay
    if "--helper" in OPTIONS:
        helper(Overlay, xrfdc)
        return
    start_carriers()                               # stops here if the options are wrong
    stop_old_helper()
    if os.path.exists(BIT + ".gz"):                # always unpack, so that an old file is never used
        with gzip.open(BIT + ".gz", "rb") as src, open(BIT, "wb") as dst:
            shutil.copyfileobj(src, dst)
    ol = program(Overlay)
    print("Nyquist zones UL, DL:", set_zones(ol.usp_rf_data_converter_0, xrfdc, *start_carriers()))
    log = open("/tmp/radiostream_zones.log", "w")
    p = subprocess.Popen([sys.executable, os.path.abspath(__file__), "--helper"] + sys.argv[1:], stdin=subprocess.DEVNULL, stdout=log, stderr=log, start_new_session=True)
    open(PID_FILE, "w").write(str(p.pid))
    for _ in range(60):                            # it needs a few seconds to connect
        time.sleep(0.5)
        if "ready" in open("/tmp/radiostream_zones.log").read():
            print("helper for the Nyquist zones is active (port 5010)")
            break
        if p.poll() is not None:
            print("helper for the Nyquist zones did not start, see /tmp/radiostream_zones.log; everything else works")
            break
    print("FPGA programmed, CMAC started")


if __name__ == "__main__":
    main()
