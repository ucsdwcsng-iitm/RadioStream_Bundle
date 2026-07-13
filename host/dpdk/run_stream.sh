#!/usr/bin/env bash
#
# run_stream.sh — launch the whole RFSoC streaming datapath from ONE terminal,
# with a friendly preflight and a plain-English summary of what it will do.
#
# Usage:
#   sudo ./run_stream.sh                 # uses ./stream.cfg, asks before starting
#   sudo ./run_stream.sh --config exp2.cfg
#   sudo ./run_stream.sh --check         # only run the checks + summary, don't start
#   sudo ./run_stream.sh --yes           # skip the confirmation prompt
#
# Override core pinning / EAL lcores via environment:
#   DPDK_LCORES=4-7  CONSUMER_CORE=2  PRODUCER_CORE=3  sudo ./run_stream.sh
#
set -u
cd "$(dirname "$0")"

# ── pretty output (colour only on a terminal) ────────────────────────────────
if [ -t 1 ]; then
    B=$'\e[1m'; DIM=$'\e[2m'; R=$'\e[31m'; G=$'\e[32m'; Y=$'\e[33m'; C=$'\e[36m'; Z=$'\e[0m'
else
    B=''; DIM=''; R=''; G=''; Y=''; C=''; Z=''
fi
ok()   { echo "  ${G}✓${Z} $*"; }
bad()  { echo "  ${R}✗${Z} $*"; }
warn() { echo "  ${Y}!${Z} $*"; }
hdr()  { echo; echo "${B}$*${Z}"; }

# ── args ─────────────────────────────────────────────────────────────────────
CFG="./stream.cfg"; ASSUME_YES=0; CHECK_ONLY=0
while [ $# -gt 0 ]; do
    case "$1" in
        --config) CFG="${2:-}"; shift 2 ;;
        --yes|-y) ASSUME_YES=1; shift ;;
        --check|--dry-run) CHECK_ONLY=1; shift ;;
        -h|--help) grep '^#' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "unknown option: $1"; exit 2 ;;
    esac
done

# ── need root (DPDK + consumer mlock); re-exec under sudo ────────────────────
if [ "$(id -u)" -ne 0 ]; then
    echo "${DIM}(need root for DPDK + memory locking — re-running with sudo)${Z}"
    exec sudo -E "$0" ${CHECK_ONLY:+--check} ${ASSUME_YES:+--yes} --config "$CFG"
fi

# ── read stream.cfg ──────────────────────────────────────────────────────────
cfg_get() { grep -E "^[[:space:]]*$1[[:space:]]*=" "$CFG" 2>/dev/null | head -1 | sed 's/#.*//; s/^[^=]*=//; s/^[[:space:]]*//; s/[[:space:]]*$//'; }

LAYERS=$(cfg_get layers);        BW=$(cfg_get bandwidth)
NCO=$(cfg_get nco_frequency)
NSLOTS=$(cfg_get num_slots);     NSAVE=$(cfg_get slots_to_save)
DL_IN=$(cfg_get dl_input);       UL_OUT=$(cfg_get ul_output)
SOCK_UL=$(cfg_get socket_ul);    SOCK_DL=$(cfg_get socket_dl)
PCIE=$(cfg_get pcie_addr)
DPDK_LCORES=${DPDK_LCORES:-4-7}; CONSUMER_CORE=${CONSUMER_CORE:-2}; PRODUCER_CORE=${PRODUCER_CORE:-3}

# ── PREFLIGHT ────────────────────────────────────────────────────────────────
hdr "Checking your setup"
PROBLEMS=0

# config file
if [ -f "$CFG" ]; then ok "config file: $CFG"
else bad "config file not found: $CFG"; PROBLEMS=$((PROBLEMS+1)); fi

# the three binaries
for b in dpdk_slot_transmission producer_dpdk consumer_dpdk; do
    if [ -x "./$b" ]; then ok "found ./$b"
    else bad "missing program: ./$b   (this bundle should ship it)"; PROBLEMS=$((PROBLEMS+1)); fi
done

# DPDK runtime present? (the sender is dynamically linked to librte_*.so)
if [ -x ./dpdk_slot_transmission ]; then
    MISSING_LIBS=$(ldd ./dpdk_slot_transmission 2>/dev/null | grep 'not found' | awk '{print $1}')
    if [ -z "$MISSING_LIBS" ]; then ok "DPDK runtime libraries present"
    else
        bad "DPDK is not installed on this machine — the sender can't run:"
        echo "$MISSING_LIBS" | sed 's/^/       missing: /'
        echo "       ${DIM}These programs need DPDK 24.11. Install it, or run on the streaming"
        echo "       server that has it. See the main README (Part B / dependencies).${Z}"
        PROBLEMS=$((PROBLEMS+1))
    fi
fi

# hugepages (DPDK needs them)
HP=$(awk '/HugePages_Total/{print $2}' /proc/meminfo 2>/dev/null)
if [ "${HP:-0}" -gt 0 ]; then ok "hugepages reserved: $HP"
else
    bad "no hugepages reserved (DPDK needs them)"
    echo "       ${DIM}Fix: echo 1024 | sudo tee /sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages${Z}"
    PROBLEMS=$((PROBLEMS+1))
fi

# config values sane
case "$LAYERS" in 1|2|4|8) ok "layers = $LAYERS  (ADCs A..D in order)" ;; *) bad "layers = '$LAYERS' (must be 1, 2, 4, or 8)"; PROBLEMS=$((PROBLEMS+1)) ;; esac
case "$BW" in
    100) REALBW="122.88" ;; 200) REALBW="245.76" ;; 400) REALBW="491.52" ;;
    *)   REALBW="" ;;
esac
if [ -n "$REALBW" ]; then ok "bandwidth = $BW -> ${REALBW} MHz sampled"
else bad "bandwidth = '$BW' (must be 100, 200, or 400)"; PROBLEMS=$((PROBLEMS+1)); fi

# DL input file exists
if [ -f "$DL_IN" ]; then ok "DL input file: $DL_IN"
else warn "DL input file not found: $DL_IN  — the producer will have nothing to send. Set 'dl_input' in $CFG."; fi

# socket dir writable
SDIR=$(dirname "${SOCK_UL:-/dev/shm/x}")
if [ -w "$SDIR" ]; then ok "socket directory writable: $SDIR"
else bad "socket directory not writable: $SDIR"; PROBLEMS=$((PROBLEMS+1)); fi

# ── SUMMARY ──────────────────────────────────────────────────────────────────
hdr "What will happen"
cat <<EOF
  ${C}Config${Z} ...... $CFG
  ${C}Layers${Z} ...... $LAYERS        ${DIM}(ADCs A..D, in order)${Z}
  ${C}Bandwidth${Z} ... ${REALBW:-?} MHz  ${DIM}(cfg $BW)${Z}   ${Y}<- the loaded FPGA bitstream MUST match${Z}
  ${C}NCO${Z} ......... ${NCO:-0} MHz    ${DIM}(RF carrier; 0 = baseband)${Z}
  ${C}Send${Z} ........ transmit ${B}$NSLOTS${Z} slots, reading DL samples from ${B}$DL_IN${Z}
  ${C}Capture${Z} ..... save the first ${B}$NSAVE${Z} uplink slots to ${B}$UL_OUT${Z}
  ${C}NIC${Z} ......... $PCIE   ${DIM}(DPDK lcores $DPDK_LCORES)${Z}

  ${DIM}Order: consumer (capture) starts, then producer (feed), then the DPDK
  sender. The sender stops on its own after $NSLOTS slots; the capture is then
  written to $UL_OUT. Press Ctrl-C at any time to stop and clean up.${Z}
EOF

if [ "$PROBLEMS" -gt 0 ]; then
    echo; echo "${R}${B}$PROBLEMS problem(s) above must be fixed before running.${Z}"
    exit 1
fi
echo; echo "${G}All checks passed.${Z}"
[ "$CHECK_ONLY" -eq 1 ] && { echo "${DIM}(--check: not starting)${Z}"; exit 0; }

if [ "$ASSUME_YES" -ne 1 ] && [ -t 0 ]; then
    printf "\n%sPress Enter to start, or Ctrl-C to abort...%s " "$B" "$Z"; read -r _
fi

# ── LAUNCH ───────────────────────────────────────────────────────────────────
CPID="" ; PPID_=""
cleanup() {
    [ -n "${_CLEANED:-}" ] && return; _CLEANED=1
    echo; echo "${B}--- stopping datapath ---${Z}"
    [ -n "$PPID_" ] && kill -INT "$PPID_" 2>/dev/null
    [ -n "$CPID"  ] && kill -INT "$CPID"  2>/dev/null   # SIGINT -> consumer flushes capture
    sleep 1
    for pid in "$PPID_" "$CPID"; do
        [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null && kill -9 "$pid" 2>/dev/null
    done
    pkill -9 -x producer_dpdk 2>/dev/null
    pkill -9 -x consumer_dpdk 2>/dev/null
    rm -f "$SOCK_UL" "$SOCK_DL"
    if [ -f "$UL_OUT" ]; then
        echo "${G}capture saved:${Z} $UL_OUT ($(du -h "$UL_OUT" 2>/dev/null | cut -f1))"
    else
        echo "${Y}no capture written${Z} (did any UL slots arrive? see consumer.log)"
    fi
    echo "logs: consumer.log  producer.log"
}
trap cleanup EXIT INT TERM

hdr "Starting"
echo "[1/3] consumer (UL capture)  -> consumer.log"
taskset -c "$CONSUMER_CORE" ./consumer_dpdk --config "$CFG" > consumer.log 2>&1 &
CPID=$!
for _ in $(seq 1 50); do [ -S "$SOCK_UL" ] && break; sleep 0.1; done

echo "[2/3] producer (DL feed)     -> producer.log"
taskset -c "$PRODUCER_CORE" ./producer_dpdk --config "$CFG" > producer.log 2>&1 &
PPID_=$!

echo "[3/3] DPDK sender (foreground; Ctrl-C to stop early)"
echo "${DIM}--------------------------------------------------------------${Z}"
./dpdk_slot_transmission -l "$DPDK_LCORES" -n 4 --proc-type=auto -a "$PCIE" -- --config "$CFG"
echo "${DIM}--------------------------------------------------------------${Z}"
echo "DPDK sender finished."
