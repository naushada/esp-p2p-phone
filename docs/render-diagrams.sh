#!/bin/sh
# Render docs/diagrams/*.mmd to docs/images/diagram-*.svg (Podman first, Docker fallback).
# Plain-text labels (no foreignObject) and fixed width/height, so simple viewers (Xcode) show them.
set -e
cd "$(dirname "$0")"
RT=podman; command -v podman >/dev/null 2>&1 || RT=docker
echo '{"executablePath":"/usr/bin/chromium-browser","args":["--no-sandbox"]}' > diagrams/.puppeteer.json
echo '{"htmlLabels":false,"flowchart":{"htmlLabels":false},"sequence":{"useMaxWidth":false},"flowchart_":{}}' > diagrams/.mermaid.json
for f in diagrams/*.mmd; do
  n=$(basename "$f" .mmd)
  $RT run --rm -v "$PWD:/data" docker.io/minlag/mermaid-cli:latest \
    -i "/data/diagrams/$n.mmd" -o "/data/images/diagram-$n.svg" \
    -p /data/diagrams/.puppeteer.json -c /data/diagrams/.mermaid.json -b white
  python3 - "images/diagram-$n.svg" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p).read()
vb = re.search(r'viewBox="[-\d.]+ [-\d.]+ ([\d.]+) ([\d.]+)"', s)
w, h = (str(round(float(x))) for x in vb.groups())
s = re.sub(r'(<svg[^>]*?) width="[^"]*"', r'\1', s, count=1)
s = re.sub(r'(<svg[^>]*?) height="[^"]*"', r'\1', s, count=1)
s = re.sub(r'(<svg[^>]*?) style="[^"]*"', r'\1', s, count=1)
s = s.replace('<svg', f'<svg width="{w}" height="{h}"', 1)
open(p, 'w').write(s)
PY
done
rm -f diagrams/.puppeteer.json diagrams/.mermaid.json
