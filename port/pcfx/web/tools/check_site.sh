#!/bin/sh
# Report the site's size and hold it to GitHub Pages' limits.
total=$(find "$1" -type f -not -path '*/.git/*' -printf '%s\n' | awk '{ s += $1; if ($1 > m) m = $1 } END { printf "%d %d", s, m }')
set -- "$1" $total
echo "$1: $(($2 / 1000000)) MB, largest file $(($3 / 1000000)) MB"
[ "$2" -le 1000000000 ] && [ "$3" -le 100000000 ] || { echo "over the GitHub Pages limits (1 GB per site, 100 MB per file)" >&2; exit 1; }
