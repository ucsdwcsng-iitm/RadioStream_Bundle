#!/usr/bin/env bash
# Checks the computer, then starts consumer, producer and bridge with the settings of stream.cfg, and stops everything together.
#   sudo ./run_stream.sh [--config file] [--check] [--yes]
#   --check: only check and show what would happen.   --yes: do not ask before starting.
# Programs missing in apps/ are built first with the example source and sink (needs gcc and make). Yours are never replaced.
set -u
HERE=$(dirname "$(readlink -f "$0")"); CFG=$HERE/stream.cfg; YES=0; CHECK=0
RH=$(realpath --relative-to=. "$HERE")      # this folder as the user sees it, for the hints
while [[ $# -gt 0 ]]; do case $1 in
  --config) [[ $# -gt 1 ]] || { echo "--config needs a file name"; exit 2; }; CFG=$(readlink -f "$2"); shift 2;;
  --yes|-y) YES=1; shift;;  --check) CHECK=1; shift;;
  -h|--help) sed -n '2,6s/^# \{0,1\}//p' "$0"; exit 0;;
  *) echo "unknown option: $1 (see --help)"; exit 2;; esac; done
[[ $(id -u) -eq 0 ]] || { echo "The network card needs root rights: sudo $0"; exit 1; }
cd "$HERE" || exit 1
# ok/bad print one result line; bad counts what has to be fixed. get <key> <default> reads a value of the settings file.
BAD=0; ok(){ echo "  ok   $*"; }; bad(){ echo "  FIX  $*"; BAD=$((BAD+1)); }
get(){ local v; v=$(sed -n "s/#.*//; s/^[[:space:]]*$1[[:space:]]*=[[:space:]]*//p" "$CFG" | tail -1 | sed 's/[[:space:]]*$//'); echo "${v:-$2}"; }
export STREAM_CFG=$CFG
AS=(); [[ -n ${SUDO_UID:-} && $SUDO_UID != 0 ]] && AS=(setpriv "--reuid=$SUDO_UID" "--regid=$SUDO_GID" --init-groups)     # producer and consumer need no root rights

echo "Checking"
[[ -r $CFG ]] || { echo "  FIX  no settings file $CFG"; exit 1; }
# the values of this computer and board come empty: they must be set before anything else is checked
PCI=$(get pcie_addr ""); BOARD=$(get board_addr ""); CORES=()
[[ -n $PCI ]] || bad "pcie_addr is empty: write the address of your network card into $(basename "$CFG") (README, B2)"
for k in bridge_core producer_core sender_core consumer_core; do v=$(get $k ""); [[ $v =~ ^[0-9]+$ ]] && CORES+=("$((10#$v))") || bad "$k is empty or not a number: write one of the cores you reserved with isolcpus (README, B3)"; done
[[ -n $BOARD ]] || bad "board_addr is empty: write the address on the board's display (README, part C, step 2)"
(( BAD )) && { echo; echo "$BAD value(s) of your computer and board to set first, at the top of $CFG."; exit 1; }
BC=${CORES[0]}; PC=${CORES[1]}; SC=${CORES[2]}; CC=${CORES[3]}
for p in rs_status producer consumer producer_tone; do
  [[ -x apps/$p ]] || { "${AS[@]}" make -s -C apps "$p" && ok "apps/$p built"; } || bad "apps/$p could not be built (sudo apt install gcc make)"; done
(( BAD )) && { echo; echo "Build the programs first, see above."; exit 1; }
# everything below needs settings that are possible; the same test as in the programs
if [[ -x apps/rs_status ]] && apps/rs_status --config "$CFG"; then ok "settings in $(basename "$CFG")"; else echo "  FIX  the settings file, see above"; exit 1; fi
LUL=$(get layers_ul 1); LDL=$(get layers_dl 1); SCHED=$(get schedule BBBBBBBBBBBBBBBBBBBB); NSLOTS=$(get num_slots 0); DL_IN=$(get dl_input tone); UL_OUT=$(get ul_output ul_slot_data.bin); SAVE=$(get slots_to_save 200)
for v in LUL LDL NSLOTS SAVE; do printf -v "$v" %d "$((10#${!v}))"; done; SAVE_BYTES=$(( SAVE * LUL * 245760 ))
pgrep -x dpdk_slot_trans >/dev/null && bad "a bridge is already running"
MISS=$(ldd ./dpdk_slot_transmission 2>&1 | grep 'not found' | tr -s ' \t' ' '); if [[ -z $MISS ]]; then ok "bridge program"; else bad "the bridge can not run here (sudo apt install libnuma1 ibverbs-providers; glibc 2.34 or newer):$MISS"; fi
HP=$(cat /sys/kernel/mm/hugepages/hugepages-2048kB/free_hugepages 2>/dev/null); [[ ${HP:-0} -ge 256 ]] && ok "$HP free hugepages" || bad "hugepages: sudo $RH/setup_host.sh"
DEV=/sys/bus/pci/devices/$PCI; IF=$(ls "$DEV/net" 2>/dev/null | head -1)
if [[ ! -e $DEV ]]; then bad "no PCI device $PCI (pcie_addr)"
elif [[ $(basename "$(readlink -f "$DEV/driver")") != mlx5_core || -z $IF ]]; then bad "$PCI is not a ConnectX card with its normal driver mlx5_core; do not bind it to vfio-pci"
else
  ok "network card $IF"
  [[ $(cat "/sys/class/net/$IF/mtu") -ge 9000 ]] && ok "jumbo frames" || bad "jumbo frames: sudo $RH/setup_host.sh"
  [[ $(cat "/sys/class/net/$IF/carrier" 2>/dev/null) == 1 ]] && ok "link is up, error correction (FEC): $(ethtool --show-fec "$IF" 2>/dev/null | sed -n 's/^Active FEC encodings\{0,1\}: *//p')" || bad "no link on $IF: is the board programmed ($RH/program_board.sh), and FEC set as in the README?"
fi
# the four cores: they must exist, be different, be reserved with isolcpus and belong to the processor of the network card
ISO=$(sed 's/,/ /g' /sys/devices/system/cpu/isolated); NODE=$(cat "$DEV/numa_node" 2>/dev/null || echo -1); CBAD=$BAD
# inlist <core> <list like 1-8,12>: true if the core is in the list
inlist(){ local r; for r in $(sed 's/,/ /g' <<<"$2"); do (( $1 >= ${r%-*} && $1 <= ${r#*-} )) && return 0; done; return 1; }
[[ $(printf '%s\n' "${CORES[@]}" | sort -u | wc -l) == 4 ]] || bad "bridge_core, producer_core, sender_core and consumer_core must be four different cores (now ${CORES[*]})"
for c in "${CORES[@]}"; do C=/sys/devices/system/cpu/cpu$c
  if [[ ! -d $C ]]; then bad "core $c does not exist: this computer has cores 0 to $(( $(nproc --all) - 1 ))"; continue; fi
  [[ $(cat "$C/online" 2>/dev/null || echo 1) == 1 ]] || bad "core $c is switched off"
  inlist "$c" "$ISO" || bad "core $c is not reserved with isolcpus; reserved are: ${ISO:-none} (README, B3)"
  (( NODE >= 0 )) && [[ ! -d $C/node$NODE ]] && bad "core $c belongs to another processor than the network card (NUMA node $NODE: lscpu | grep NUMA)"
  for o in "${CORES[@]}"; do (( o != c )) && inlist "$o" "$(cat "$C/topology/thread_siblings_list")" && bad "cores $c and $o are two threads of the same physical core (hyper-threading): take another one (README, B3)"; done
done
(( BAD == CBAD )) && ok "processor cores ${CORES[*]}"
DL=0; UL=0; [[ $SCHED == *[DdBb]* ]] && DL=1; [[ $SCHED == *[UuBb]* ]] && UL=1
if (( DL )) && [[ $DL_IN != tone && $DL_IN != own ]]; then "${AS[@]}" test -r "$DL_IN" && ok "DL file $DL_IN" || bad "can not read the DL file $DL_IN (dl_input; looked for in $HERE)"; fi
if (( UL )); then T=$UL_OUT; [[ -e $T ]] || T=$(dirname "$T"); "${AS[@]}" test -w "$T" || bad "can not write $UL_OUT (ul_output)"; fi
if (( UL )); then FREE=$(( $(awk '/MemAvailable/{print $2}' /proc/meminfo) * 1024 )); (( SAVE_BYTES < FREE / 10 * 8 )) && ok "memory for $SAVE UL slots ($(( SAVE_BYTES / 1048576 )) MiB)" || bad "not enough memory for $SAVE UL slots (slots_to_save)"; fi

# Nyquist zones: the converters are set on the board; the helper of program_fpga.py listens there for the carriers
read -r FUL FDL _ < <(apps/rs_status --carrier "$CFG"); zone(){ awk -v f="$1" 'BEGIN{print (f > 2457.6) ? 2 : 1}'; }; ZUL=$(zone "$FUL"); ZDL=$(zone "$FDL")
[[ -n $(get nco_ul_slots "")$(get nco_dl_slots "") ]] && bad "another carrier in every slot (nco_ul_slots, nco_dl_slots) is not available with this bitstream: about 1 slot in 100 gets a wrong carrier"
# set_zones: sends the carriers to the helper on the board. It answers "zones <UL> <DL>"; before that "wait" if it loads the bitstream again.
set_zones(){
  local a=; { exec 3<>"/dev/tcp/$BOARD/5010"; } 2>/dev/null || return 1
  printf 'carrier %s %s\n' "$FUL" "$FDL" >&3; read -r -t 8 a <&3
  if [[ $a == wait ]]; then
    echo "  ...  other Nyquist zones than in the last run: the board loads its bitstream again, about 20 seconds"; read -r -t 60 a <&3
    for _ in {1..40}; do [[ $(cat "/sys/class/net/$IF/carrier" 2>/dev/null) == 1 ]] && break; sleep 0.5; done; sleep 2
    [[ $(cat "/sys/class/net/$IF/carrier" 2>/dev/null) == 1 ]] || { echo "       the 100G link did not come back"; return 1; }
  fi
  exec 3>&-; [[ $a == "zones $ZUL $ZDL" ]]; }
export -f set_zones; export BOARD FUL FDL ZUL ZDL IF
if (( CHECK )); then timeout 5 bash -c "exec 3<>/dev/tcp/$BOARD/5010" 2>/dev/null && ok "board at $BOARD answers; Nyquist zones UL $ZUL, DL $ZDL will be set when the run starts" \
  || bad "no answer from the board at $BOARD (port 5010): is board_addr the address on its display, and is it programmed since it was switched on ($RH/program_board.sh)?"
elif timeout 100 bash -c set_zones; then ok "Nyquist zones set on the board: UL $ZUL, DL $ZDL"
else bad "the board at $BOARD does not set the Nyquist zones: program the board again ($RH/program_board.sh), is board_addr right?"; fi

echo; echo "Run: UL $LUL channel(s), DL $LDL channel(s), schedule $SCHED, $([[ $NSLOTS == 0 ]] && echo 'until Ctrl+C' || echo "$NSLOTS slots, $(( NSLOTS / 2000 )) s")"
(( DL )) && echo "  DL from $DL_IN"; (( UL )) && echo "  first $SAVE UL slots to $UL_OUT"
(( BAD )) && { echo; echo "$BAD point(s) to fix first."; exit 1; }
(( CHECK )) && exit 0
(( YES )) || { read -rp "Enter starts, Ctrl+C stops. " _ || exit 1; }

P=; C=; B=
# stop: ends the bridge first, then the two programs, and waits for each (the consumer writes its file at the end). finish: prints the summary.
stop(){ trap '' INT TERM; local x; for x in $B $P $C; do kill -TERM "$x" 2>/dev/null; wait "$x" 2>/dev/null; done; }
finish(){ echo; grep -h 'finished' producer.log 2>/dev/null; grep -h 'finished\|sink_' consumer.log 2>/dev/null; grep -E '^(DL slots (sent|left)|UL packets)' bridge.log; echo "Logs: bridge.log producer.log consumer.log"; }
trap 'stop; finish; exit 130' INT TERM
rm -f producer.log consumer.log bridge.log; "${AS[@]}" touch producer.log consumer.log bridge.log || { echo "can not write to $HERE"; exit 1; }
(( UL )) && { "${AS[@]}" taskset -c "$CC" apps/consumer "$UL_OUT" "$SAVE" > consumer.log 2>&1 & C=$!; }
if (( DL )); then case $DL_IN in
  tone) "${AS[@]}" taskset -c "$PC" apps/producer_tone > producer.log 2>&1 & P=$!;;
  own)  "${AS[@]}" taskset -c "$PC" apps/producer > producer.log 2>&1 & P=$!;;
  *)    "${AS[@]}" taskset -c "$PC" apps/producer "$DL_IN" > producer.log 2>&1 & P=$!;; esac; fi
sleep 1
for n in consumer:$C producer:$P; do p=${n#*:}; [[ -z $p ]] || kill -0 "$p" 2>/dev/null || { echo "The ${n%%:*} did not start:"; tail -5 "${n%%:*}.log"; [[ ${n%%:*} == producer && $DL_IN == own ]] && echo "dl_input = own: build your source first (README, Connect your own application)."; stop; exit 1; }; done
ulimit -l unlimited; setsid ./dpdk_slot_transmission -l "$BC" -a "$PCI" --proc-type=primary --file-prefix=radiostream -- --config "$CFG" > bridge.log 2>&1 & B=$!
echo "Running. The radio starts at the next frame 0, after up to 15 s. Live numbers: apps/rs_status"
wait "$B"; RC=$?; B=; stop; finish; (( RC == 0 )) || { echo "The bridge ended with error $RC:"; tail -5 bridge.log; }; exit $RC
