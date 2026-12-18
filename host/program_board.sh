#!/usr/bin/env bash
# Programs the RFSoC 4x2 from this computer, with board_addr, board_user and board_password of stream.cfg. Needed after every power-on of the board.
#   ./program_board.sh [--config file] [--no-fec]
# If board_password is empty, the script asks for it. --no-fec: RS-FEC off on the board; the network card must then be set to off as well.
set -euo pipefail
HERE=$(dirname "$(readlink -f "$0")"); CFG=$HERE/stream.cfg; FPGA=$HERE/../fpga; FEC=--fec; DIR=radiostream_bundle      # DIR: folder in the home folder of the board
RH=$(realpath --relative-to=. "$HERE")      # this folder as the user sees it, for the hints
while [[ $# -gt 0 ]]; do case $1 in
  --config) [[ $# -gt 1 ]] || { echo "--config needs a file name"; exit 2; }; CFG=$2; shift 2;;
  --no-fec) FEC=; shift;;
  -h|--help) sed -n '2,4s/^# \{0,1\}//p' "$0"; exit 0;;
  *) echo "unknown option: $1 (see --help)"; exit 2;; esac; done
[[ -r $CFG ]] || { echo "can not read the settings file $CFG"; exit 1; }
# get <key>: a value of the settings file
get(){ sed -n "s/\r$//; s/#.*//; s/^[[:space:]]*$1[[:space:]]*=[[:space:]]*//p" "$CFG" | tail -1 | sed 's/[[:space:]]*$//'; }
BOARD=$(get board_addr); NAME=$(get board_user); NAME=${NAME:-xilinx}; PW=$(get board_password)
[[ -n $BOARD ]] || { echo "board_addr is empty: write the address on the board's display into $CFG first (README, part C, step 2)."; exit 1; }
[[ $BOARD =~ ^[A-Za-z0-9][A-Za-z0-9.:-]*$ ]] || { echo "board_addr is not an address: $BOARD"; exit 1; }
[[ $NAME =~ ^[A-Za-z0-9_][A-Za-z0-9._-]*$ ]] || { echo "board_user is not a login name: $NAME"; exit 1; }
BITS=$FPGA/bitstreams/100MHz; for f in "$BITS"/eth_project_wrapper.{bit.gz,hwh} "$FPGA/program_fpga.py"; do [[ -r $f ]] || { echo "missing: $f"; exit 1; }; done
timeout 5 bash -c "exec 3<>/dev/tcp/$BOARD/22" 2>/dev/null || { echo "No answer from $BOARD (ssh, port 22): is the board switched on and booted, and is board_addr the address on its display? Try: ping $BOARD"; exit 1; }
# RS-FEC must be the same on the board and the network card, otherwise there is no link
PCI=$(get pcie_addr); IF=$(ls "/sys/bus/pci/devices/$PCI/net" 2>/dev/null | head -1) || true
[[ -n $PCI && -n $IF ]] || { echo "pcie_addr is empty or no network card is there: set it in $CFG first (README, B2)."; exit 1; }
command -v ethtool >/dev/null || { echo "ethtool is missing: sudo apt install ethtool (README, B1)."; exit 1; }
NIC=$(ethtool --show-fec "$IF" 2>/dev/null | sed -n 's/^Configured FEC encodings\{0,1\}: *//p')
if [[ -n $FEC && $NIC != *RS* ]]; then echo "The network card $IF has RS-FEC ${NIC:-unknown}, the board would get RS-FEC on. Run sudo $RH/setup_host.sh first, or use --no-fec."; exit 1; fi
if [[ -z $FEC && $NIC != *Off* ]]; then echo "The network card $IF has RS-FEC ${NIC:-unknown}, the board would get RS-FEC off. Run sudo $RH/setup_host.sh --fec off first, or leave out --no-fec."; exit 1; fi
[[ -n $PW ]] || { read -rsp "Password of $NAME on the board: " PW; echo; }

# board <command>: runs a command on the board. ssh gets the password from a small helper that reads it from the environment,
# so it is in no command line and in no other file.
TMP=$(mktemp -d); trap 'rm -f "$TMP/askpass"; rmdir "$TMP"' EXIT
printf '#!/bin/sh\nprintf "%%s\\n" "$BOARD_PW"\n' > "$TMP/askpass"; chmod 700 "$TMP/askpass"
board(){ BOARD_PW=$PW SSH_ASKPASS=$TMP/askpass SSH_ASKPASS_REQUIRE=force ssh -T -o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new -o PubkeyAuthentication=no \
  -o PreferredAuthentications=password,keyboard-interactive -o NumberOfPasswordPrompts=1 "$NAME@$BOARD" "$1"; }

echo "Copying the files to $NAME@$BOARD"
tar -cf - -C "$BITS" eth_project_wrapper.bit.gz eth_project_wrapper.hwh -C "$(readlink -f "$FPGA")" program_fpga.py | board "mkdir -p $DIR && tar --no-same-owner -xf - -C $DIR" || {
  echo "The board did not accept the files. \"Permission denied\": correct board_user and board_password in $CFG."
  echo "\"Host key verification failed\" after a new SD card: ssh-keygen -R $BOARD, then try again."; exit 1; }
echo "Programming, about half a minute"
# sudo on the board reads the password from the input; the login shell (-l) sets up PYNQ
printf '%s\n' "$PW" | board "cd $DIR && sudo -S -p '' bash -lc 'exec python3 program_fpga.py $FEC'" || { echo "Programming failed, see above."; exit 1; }

for _ in {1..20}; do [[ $(cat "/sys/class/net/$IF/carrier" 2>/dev/null) == 1 ]] && { echo "100G link is up on $IF"; exit 0; }; sleep 0.5; done
echo "The board is programmed, but there is no link on $IF: check the cable and the transceivers, and that pcie_addr is the port connected to the board."; exit 1
