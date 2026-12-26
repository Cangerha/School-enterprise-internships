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
  if [ -d camera ]; then
    echo "=== compile camera ==="
    if arm-linux-gcc -Wall -O2 camera/main.c camera/src/*.c -o bin/camera.new -I camera/inc -L camera/lib -lpthread -ljpeg -lapi_v4l2_arm1; then
      echo "camera exit=0"
      mv bin/camera.new bin/camera
      ls -l bin/camera
    else
      echo "camera compile failed (optional module)"
      rm -f bin/camera.new
    fi
  fi
} > "$LOG" 2>&1
