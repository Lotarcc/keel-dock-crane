#!/bin/bash
# What the crane costs, in the running test game: bash tests/tools/cost.sh   (about 45 s; nothing else should be using the graphics card)
: "${KEEL:?set KEEL to the folder of Keel in the game, .../Voyage/Binaries/Win64/keel}"
K="$KEEL/keelctl.exe"; k() { MSYS_NO_PATHCONV=1 "$K" "$@"; }
[ $(k crane state | grep -c idle) = 1 ] || { echo "someone is operating a crane"; exit 1; }
m() { sleep 1; k perf > /dev/null; sleep 4; printf '%-34s' "$1"; k perf | tr -d '\r' | awk '/frames/{f=$3; s=$NF=="ms"?$(NF-1):$NF} /^Keel/{a=$3} /^DockCrane/{b=$2} END{printf "%6.2f ms (%3.0f fps), 1%% slower than %6.2f | Keel %.3f  DockCrane %.3f ms\n",f,1000/f,s,a,b}'; }
cam() { k cam 664300 224600 3300 -12 -65 0.05 > /dev/null; }   # Probe's free camera: the same view with and without the mod
k enable Probe > /dev/null; sleep 2; cam; m "dock seen from a fixed point"; k disable DockCrane > /dev/null; sleep 2; m "same, mod switched off"; k enable DockCrane > /dev/null; sleep 5; k cam off > /dev/null; k disable Probe > /dev/null
k crane on 1 > /dev/null; sleep 4; k crane look 18 -14 > /dev/null; sleep 1
m "in the cab, standing still"
k crane goto 665298 224500 1500 0 > /dev/null; m "in the cab, moving the hook"
k crane goto 665298 223790 2870 0 > /dev/null; sleep 5
for e in $(k find SceneCaptureComponent2D 20 | grep StaticMeshActor | tr -d "\r"); do k set "$e" TextureTarget None > /dev/null; done; m "in the cab, hook camera off"
k crane off > /dev/null; k reload DockCrane > /dev/null
