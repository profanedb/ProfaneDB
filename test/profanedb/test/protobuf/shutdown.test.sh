#!/bin/sh
# SIGTERM must stop the server cleanly, exiting with 0
# Usage: shutdown.test.sh <profanedb_server> <proto_path> <src> <schema_path>
set -eu

dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

"$1" -I "$2" -I "$3" -S "$4" --rocksdb_path "$dir/db" --listen 127.0.0.1:0 > "$dir/log" 2>&1 &
pid=$!

for i in $(seq 100); do
    grep -q listening "$dir/log" && break
    sleep 0.1
done
grep -q listening "$dir/log" || { cat "$dir/log"; kill $pid; exit 1; }

kill -TERM $pid
wait $pid
