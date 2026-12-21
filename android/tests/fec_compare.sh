#!/bin/bash
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -O2 -I"$1/include" -Dedacs_bch=reference_bch -c "$1/src/protocol/edacs/edacs-bch3.c" -o "$tmp/ref.o"
cc -O2 -I"$1/include" -c ../fec/edacs.c -o "$tmp/new.o"
c++ -std=c++17 -O2 -I"$1/include" fec_compare.cpp "$tmp"/*.o -o "$tmp/compare"
"$tmp/compare"
