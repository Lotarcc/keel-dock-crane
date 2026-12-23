# Leaves the dock until its containers are really gone from memory, then returns and compares the moved ones.
: "${KEEL:?set KEEL to the folder of Keel in the game, .../Voyage/Binaries/Win64/keel}"
export MSYS_NO_PATHCONV=1; B=$KEEL; k(){ $B/keelctl.exe "$@"; }
all(){ for c in Large Large_Closed Large_double Large_Forklift Large_Forklift_B; do k actors BP_Inventory_Container_${c}_C; done; }; n(){ all | grep -c yaw; }
k crane off >/dev/null; all | sort > /tmp/before.txt; echo "before: $(grep -c yaw /tmp/before.txt) containers, $(grep -c Movable /tmp/before.txt) moved"
k tp 740000 300000 5000 >/dev/null; for i in $(seq 1 25); do sleep 1; k call KismetSystemLibrary CollectGarbage >/dev/null; [ "$(n)" = 0 ] && break; done; echo "away: $(n) in memory"
k tp 664700 217900 700 >/dev/null; for i in $(seq 1 25); do sleep 1; [ "$(n)" -ge "$(grep -c yaw /tmp/before.txt)" ] && break; done; sleep 1; k tp 664700 217900 700 >/dev/null; all | sort > /tmp/after.txt
diff /tmp/before.txt /tmp/after.txt > /tmp/rt.diff && echo "identical after reload, $(grep -c Movable /tmp/after.txt) moved" || head -20 /tmp/rt.diff
