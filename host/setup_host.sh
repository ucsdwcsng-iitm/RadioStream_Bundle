#!/usr/bin/env bash
# Prepares the computer after every restart: interface up, jumbo frames, error correction (RS-FEC) of the network card, hugepages.
#   sudo ./setup_host.sh [--config file] [--fec rs|off]      default: rs, as in program_board.sh. The card is pcie_addr of stream.cfg.
set -u
HERE=$(dirname "$(readlink -f "$0")"); CFG=$HERE/stream.cfg; FEC=rs
while [[ $# -gt 0 ]]; do case $1 in
  --config) [[ $# -gt 1 ]] || { echo "--config needs a file name"; exit 2; }; CFG=$(readlink -f "$2"); shift 2;;
  --fec) FEC=${2:-}; shift $(( $# > 1 ? 2 : 1 ));;
  -h|--help) sed -n '2,3s/^# \{0,1\}//p' "$0"; exit 0;;
  *) echo "unknown option: $1 (see --help)"; exit 2;; esac; done
[[ $FEC == rs || $FEC == off ]] || { echo "--fec rs or --fec off"; exit 2; }
[[ $(id -u) -eq 0 ]] || { echo "Run it with sudo."; exit 1; }
[[ -r $CFG ]] || { echo "can not read the settings file $CFG"; exit 1; }

PCI=$(sed -n 's/#.*//; s/^[[:space:]]*pcie_addr[[:space:]]*=[[:space:]]*//p' "$CFG" | tail -1 | tr -d '[:space:]'); DEV=/sys/bus/pci/devices/$PCI
[[ -n $PCI ]] || { echo "pcie_addr is empty: write the address of your network card into $CFG first (README, B2)."; exit 1; }
[[ -e $DEV ]] || { echo "There is no network card at pcie_addr = $PCI. Look for yours with: lspci | grep -i mellanox (README, B2)."; exit 1; }
DRV=$(basename "$(readlink "$DEV/driver")" 2>/dev/null); DRV=${DRV:-none}; [[ $DRV == mlx5_core ]] || { echo "$PCI uses the driver $DRV, not mlx5_core: it is no ConnectX card, or it was bound to another driver such as vfio-pci (README, B2)."; exit 1; }
IF=$(ls "$DEV/net" 2>/dev/null | head -1); [[ -n $IF ]] || { echo "$PCI has no network interface: is the driver mlx5_core loaded completely? (sudo dmesg | grep mlx5)"; exit 1; }

ip link set "$IF" mtu 9000 && ip link set "$IF" up || exit 1
ethtool --set-fec "$IF" encoding "$FEC" || exit 1
N=/sys/kernel/mm/hugepages/hugepages-2048kB/nr_hugepages; [[ $(cat $N) -ge 1024 ]] || echo 1024 > $N
[[ $(cat $N) -ge 1024 ]] || { echo "Only $(cat $N) of 1024 hugepages could be reserved: the memory is too fragmented or too small. Restart and run this script first."; exit 1; }
sleep 3; echo "$IF: mtu $(cat /sys/class/net/$IF/mtu), FEC $(ethtool --show-fec "$IF" | sed -n 's/^Configured FEC encodings\{0,1\}: *//p'), link $( [[ $(cat /sys/class/net/$IF/carrier 2>/dev/null) == 1 ]] && echo up || echo 'down (normal until the board is programmed)'), $(cat $N) hugepages"
