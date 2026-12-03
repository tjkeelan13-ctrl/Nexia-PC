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
test -s "$notes"
cd "$archive"
files=("$msix" Nexia-PC-test.cer SHA256SUMS.txt BUILD-SOURCE.txt Nexia-PC-source.zip zlib-1.3.1.tar.gz)
for file in "${files[@]}"; do test -s "$file"; done
python3 - "$msix" "$commit" "$version" <<'PY'
import hashlib, pathlib, sys, zipfile
package = pathlib.Path(sys.argv[1])
source = pathlib.Path('BUILD-SOURCE.txt').read_text(encoding='utf-8-sig').splitlines()
if f'Source commit: {sys.argv[2]}' not in source or f'Package version: {sys.argv[3]}' not in source:
    sys.exit('Build provenance does not match the requested commit and version.')
expected = hashlib.sha256(package.read_bytes()).hexdigest() + "  " + package.name
if pathlib.Path('SHA256SUMS.txt').read_text(encoding='utf-8-sig').strip().lower() != expected.lower():
    sys.exit('Signed package checksum mismatch.')
with zipfile.ZipFile('Nexia-PC-source.zip') as source_zip:
    if source_zip.comment != sys.argv[2].encode() or source_zip.testzip() is not None:
        sys.exit('The corresponding source archive must match the release commit.')
PY
state=""
if state=$(gh release view "$tag" -R "$repo" --json isDraft,targetCommitish,assets); then
  existing=$(jq -r .targetCommitish <<< "$state")
  if [[ $existing =~ ^[a-f0-9]{40}$ && $existing != "$commit" ]]; then
    echo "Release belongs to a different source commit" >&2
    exit 1
  fi
else
  state=""
fi
# --target alone is ignored when a tag already exists. Resolve the tag itself,
# including annotated tags, before attaching binary and corresponding source.
ref="refs/tags/$tag"
existing_ref=$(gh api "repos/$repo/git/matching-refs/tags/$tag" --jq ".[] | select(.ref == \"$ref\") | .ref")
if [[ -z "$existing_ref" ]]; then
  # Two runs may race to create the same version. Both must resolve it below.
  gh api --method POST "repos/$repo/git/refs" -f "ref=$ref" -f "sha=$commit" >/dev/null ||
    echo "Tag creation did not succeed; checking whether another run created it." >&2
fi
actual=$(gh api "repos/$repo/commits/$ref" --jq .sha)
[[ $actual == "$commit" ]] || { echo "Release tag points to a different source commit" >&2; exit 1; }
if [[ -n "$state" ]]; then
  if [[ $(jq -r .isDraft <<< "$state") == false ]]; then
    # A retry may produce a new ephemeral signing cert. Keep the original matching pair public.
    for file in "${files[@]}"; do jq -e --arg name "$file" 'any(.assets[]; .name==$name and .size>0)' <<< "$state" >/dev/null; done
    exit 0
  fi
else
  gh release create "$tag" -R "$repo" --draft --prerelease --verify-tag --target "$commit" \
    --title "Nexia PC $version" --notes-file "$notes"
fi
gh release upload "$tag" -R "$repo" --clobber "${files[@]}"
gh release edit "$tag" -R "$repo" --draft=false --prerelease --notes-file "$notes"
