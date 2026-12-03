#!/usr/bin/env bash
# Run on a trusted integration push, after Windows has signed and verified this artifact.
set -euo pipefail
repo=${GITHUB_REPOSITORY:?}
version=${MSIX_VERSION:?}
commit=${RELEASE_COMMIT:?}
tag="v$version"
archive=$(realpath "${1:?signed artifact directory}")
notes=$(realpath "${2:?release notes file}")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ && $commit =~ ^[a-f0-9]{40}$ ]]
msix="Nexia-PC-$version-x64-test.msix"
cd "$archive"
files=("$msix" Nexia-PC-test.cer SHA256SUMS.txt BUILD-SOURCE.txt Nexia-PC-source.zip zlib-1.3.1.tar.gz)
for file in "${files[@]}"; do test -s "$file"; done
python3 - "$msix" "$commit" "$version" <<'PY'
import hashlib, pathlib, sys
package = pathlib.Path(sys.argv[1])
source = pathlib.Path('BUILD-SOURCE.txt').read_text(encoding='utf-8-sig').splitlines()
assert f'Source commit: {sys.argv[2]}' in source and f'Package version: {sys.argv[3]}' in source
expected = hashlib.sha256(package.read_bytes()).hexdigest() + "  " + package.name
assert pathlib.Path('SHA256SUMS.txt').read_text(encoding='utf-8-sig').strip().lower() == expected.lower()
PY
if state=$(gh release view "$tag" -R "$repo" --json isDraft,targetCommitish,assets); then
  existing=$(jq -r .targetCommitish <<< "$state")
  [[ $existing == "$commit" ]] || { echo "Release tag belongs to a different source commit"; exit 1; }
  if [[ $(jq -r .isDraft <<< "$state") == false ]]; then
    # A retry may produce a new ephemeral signing cert. Keep the original matching pair public.
    for file in "${files[@]}"; do jq -e --arg name "$file" 'any(.assets[]; .name==$name and .size>0)' <<< "$state" >/dev/null; done
    exit 0
  fi
else
  gh release create "$tag" -R "$repo" --draft --prerelease --target "$commit" \
    --title "Nexia PC $version" --notes-file "$notes"
fi
gh release upload "$tag" -R "$repo" --clobber "${files[@]}"
gh release edit "$tag" -R "$repo" --draft=false --prerelease --notes-file "$notes"
