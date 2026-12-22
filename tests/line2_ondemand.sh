#!/bin/sh
# Line 2 of dsp/ceezy.dsp runs under `ondemand`: on the frames of a tone with
# two lines and on those of the note events. The voice without it
# (scripts/portable_voice.py: line 2 computed on every frame) must render the
# same samples, to the bit, while Line Select changes before, during and after
# notes, through a damp and a key handed over with the gate held.
#   tests/line2_ondemand.sh [FAUSTPROBE]
set -eu
probe=${1:-faustprobe}
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
python3 -I scripts/portable_voice.py generated/ceezy-portable.dsp
schedule="--set Line_Select=0 --set Ring_Modulation=1
  --at 0 key=60 --at 0 gate=1 --at 8000 gate=0 --at 12000 Line_Select=3
  --at 14000 key=64 --at 14000 gate=1 --at 20000 Line_Select=0 --at 26000 Line_Select=2
  --at 30000 gate=0 --at 34000 key=67 --at 34000 gate=1 --at 38000 damp=1 --at 38100 damp=0
  --at 40000 Line_Select=1 --at 41000 gate=0 --at 41000 key=48 --at 41001 gate=1
  --at 45000 Line_Select=3 --at 52000 gate=0"
for tone in "" "--set DCA_2_Level_1=0 --set Line_2_Level=50 --set Noise_Modulation=1"; do
    # shellcheck disable=SC2086
    out=$("$probe" -I dsp --nvoices 0 -n 70000 $schedule $tone \
        --compare generated/ceezy-portable.dsp --tolerance 0 dsp/ceezy.dsp 2>&1) || { echo "$out"; exit 1; }
done
echo "line 2 under ondemand: the same samples as computed on every frame"
