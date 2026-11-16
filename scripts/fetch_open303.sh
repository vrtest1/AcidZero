#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
# Download Open303 (MIT, (c) 2009 Robin Schmidt) r5 into third_party/open303/.
# Open303 is NOT part of this repository; run this once before building.
set -e
cd "$(dirname "$0")/.."
B=https://svn.code.sf.net/p/open303/code
D=third_party/open303
mkdir -p $D/Source/DSPCode
for f in License.txt ReadMe.txt; do curl -fsSL "$B/$f" -o $D/$f; done
curl -fsSL "$B/Source/DSPCode/" | sed -n 's/.*<a href="\([A-Za-z_][^"/]*\)".*/\1/p' | while read -r f; do
  curl -fsSL "$B/Source/DSPCode/$f" -o "$D/Source/DSPCode/$f"
done
echo "Open303 fetched: $(ls $D/Source/DSPCode | wc -l) files in $D"
