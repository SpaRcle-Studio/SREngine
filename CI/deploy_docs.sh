#!/usr/bin/env bash
# Publishes a built documentation version to the gh-pages branch.
# Usage: bash CI/deploy_docs.sh <version> <title> <dist dir>
# The layout matches mike: one folder per version and versions.json at the root, which the version select reads.
set -euo pipefail

VERSION="$1"
TITLE="$2"
DIST="$(cd "$3" && pwd)"
WORKTREE="$(mktemp -d)"

update_versions() {
  python3 - "$VERSION" "$TITLE" <<'EOF'
import json, os, sys

version, title = sys.argv[1], sys.argv[2]
versions = json.load(open('versions.json')) if os.path.exists('versions.json') else []
versions = [entry for entry in versions if entry.get('version') != version]
versions.append({'version': version, 'title': title, 'aliases': []})

def order(entry):
    if entry['version'] == 'latest':
        return (0, ())
    return (1, tuple(-int(part) if part.isdigit() else 0 for part in entry['version'].split('.')))

versions.sort(key=order)
with open('versions.json', 'w') as file:
    json.dump(versions, file, indent=2)
    file.write('\n')
EOF
}

publish() {
  git -C "$WORKTREE" fetch -q --depth 1 origin gh-pages
  git -C "$WORKTREE" checkout -q --detach --force FETCH_HEAD
  git -C "$WORKTREE" clean -q -fdx

  cd "$WORKTREE"
  rm -rf "$VERSION"
  cp -r "$DIST" "$VERSION"
  update_versions

  # GitHub Pages serves only the root 404.html; the latest version's page loads its assets by absolute paths.
  if [ "$VERSION" = "latest" ]; then
    cp latest/404.html 404.html
    # Search engines and messengers request the icon from the root of the domain.
    cp latest/favicon.ico favicon.ico
  fi

  if [ ! -f index.html ]; then
    printf '<!DOCTYPE html><meta charset="utf-8"><meta http-equiv="refresh" content="0; url=latest/"><link rel="canonical" href="latest/">\n' > index.html
  fi

  # Without it Jekyll drops the _astro asset folders.
  touch .nojekyll

  git add -A
  if git diff --cached --quiet; then
    echo "Documentation $VERSION is up to date."
    return 0
  fi

  git commit -q -m "Deployed documentation $VERSION from ${GITHUB_SHA:-local}"
  git push -q origin HEAD:gh-pages
}

git fetch -q --depth 1 origin gh-pages
git worktree add -q --detach "$WORKTREE" FETCH_HEAD

for attempt in 1 2 3 4; do
  if (publish); then
    exit 0
  fi
  echo "Publishing failed (attempt $attempt), retrying on the new gh-pages."
  sleep $((attempt * 5))
done

echo "::error::Could not publish documentation $VERSION to gh-pages."
exit 1
