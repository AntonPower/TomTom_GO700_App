#!/bin/sh
# Spielt die Szenarien in tests/ gleichzeitig mit dem echten ARM-Programm auf dem Mac durch; Bilder: build/bilder.
set -e
cd "$(dirname "$0")"
./build.sh
clang -O2 -Wno-empty-body -o build/armtest tools/armtest.c
pids=
for t in tests/*.txt; do
  n=$(basename "$t" .txt); mkdir -p "build/bilder/$n"
  build/armtest build/testapp "$t" "build/bilder/$n" > "build/$n.log" 2>&1 & pids="$pids $!"
done
rc=0; for p in $pids; do wait "$p" || rc=1; done
cat build/*.log; exit $rc
