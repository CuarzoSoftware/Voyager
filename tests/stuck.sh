#!/bin/bash
# When a page or a video is stuck: saves what each thread of the pages is waiting for (needs gdb). Changes nothing.
out=${1:-/tmp/cz-voyager-stuck.txt}; : > "$out"
for p in $(pgrep -x WPEWebProcess) $(pgrep -x cz-voyager); do
    echo "#### $p $(cat /proc/$p/comm)" >> "$out"
    timeout 25 gdb -p "$p" -batch -iex "set debuginfod enabled off" -iex "set sysroot /" -ex "thread apply all bt 25" 2>/dev/null | grep -E '^#|^Thread' >> "$out"
done
echo "Saved in $out"
