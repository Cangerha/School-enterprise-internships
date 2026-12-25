#!/bin/bash
set -euo pipefail
cd /mnt/hgfs/share/project || exit 1
export PATH=/usr/local/arm/5.4.0/usr/bin:$PATH
LOG=/mnt/hgfs/share/project/build.log
rm -f bin/main bin/main.new
{
  echo "=== compiler ==="
  arm-linux-gcc -v 2>&1 | tail -n 1
  echo "=== compile project ==="
  if arm-linux-gcc -Wall -O2 src/*.c -o bin/main.new -I inc -lm -lrt; then
    echo "exit=0"
  else
    rc=$?
    echo "exit=$rc"
    rm -f bin/main.new
    exit "$rc"
  fi
  mv bin/main.new bin/main
  ls -l bin/main
} > "$LOG" 2>&1
