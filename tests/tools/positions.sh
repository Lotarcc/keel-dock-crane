# positions.sh <file>: every container of the dock with its position, sorted. Go there first (Probe: tp 664700 217900 700).
: "${KEEL:?set KEEL to the folder of Keel in the game, .../Voyage/Binaries/Win64/keel}"
B=$KEEL
for c in Large Large_Closed Large_double Large_Forklift Large_Forklift_B; do $B/keelctl.exe actors BP_Inventory_Container_${c}_C; done | grep yaw | sort > "$1"; echo "$(wc -l < "$1") containers, $(grep -c Movable "$1") moved"
