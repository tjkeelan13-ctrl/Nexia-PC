#!/usr/bin/env bash
# Called after the workflow has verified the successful source run and downloaded its signed package.
set -euo pipefail
folder=$(realpath "${1:?verified artifact directory}")
repo=${GITHUB_REPOSITORY:?}
commit=${SOURCE_COMMIT:?}
run=${SOURCE_RUN:?}
[[ $commit =~ ^[a-f0-9]{40}$ && $run =~ ^[1-9][0-9]*$ ]]
version=$(python3 "$(dirname -- "$0")/verify-download.py" "$folder" "$commit")
tag="nexia-gl-test-v$version"
ref="refs/tags/$tag"
existing=$(gh api "repos/$repo/git/matching-refs/tags/$tag" --jq ".[]|select(.ref==\"$ref\")|.ref")
if [[ -z $existing ]]; then
    gh api --method POST "repos/$repo/git/refs" -f "ref=$ref" -f "sha=$commit" >/dev/null || true
fi
[[ $(gh api "repos/$repo/commits/$ref" --jq .sha) == "$commit" ]]
notes="$RUNNER_TEMP/gl-release.md"
cat > "$notes" <<NOTES
This side-by-side x64 Developer Mode test adds a Mesa desktop OpenGL shader, two WGL frames presented to a CoreWindow, and an on-console result dialog with the adapter and reported shader model. After saving the OpenGL result, the optional GPU test checks whether a shader model 6.0 compute shader returns the expected value on the same adapter. This is the hardware qualification package for the Geometry Dash renderer investigation. Geometry Dash gameplay on Series X remains unverified.

Download the MSIX. If Device Portal requests a dependency, select the accompanying Microsoft.VCLibs.x64.14.00.appx. The matching public certificate, checksums and corresponding source archives are included.

[Verified build and three platform checks](https://github.com/$repo/actions/runs/$run) · [Source](https://github.com/$repo/tree/$commit)
NOTES
if ! state=$(gh release view "$tag" -R "$repo" --json apiUrl,isDraft,isPrerelease); then
    gh release create "$tag" -R "$repo" --draft --prerelease --latest=false --verify-tag --target "$commit" \
        --title "Nexia PC OpenGL hardware test $version" --notes-file "$notes"
    state=$(gh release view "$tag" -R "$repo" --json apiUrl,isDraft,isPrerelease)
fi
jq -e '.isPrerelease' <<< "$state" >/dev/null
if [[ $(jq -r '.isDraft' <<< "$state") == true ]]; then
    gh release upload "$tag" -R "$repo" --clobber "$folder"/*
fi
url=$(jq -r .apiUrl <<< "$state")
id=${url##*/}
[[ $id =~ ^[1-9][0-9]*$ ]]
assets="$RUNNER_TEMP/gl-release-assets.json"
gh api "repos/$repo/releases/$id/assets?per_page=100" > "$assets"
files=("$folder"/*)
[[ $(jq length "$assets") -eq ${#files[@]} ]]
for file in "${files[@]}"; do
    digest=$(sha256sum "$file" | cut -d ' ' -f 1)
    jq -e --arg name "${file##*/}" --arg hash "sha256:$digest" 'any(.[]; .name==$name and .digest==$hash)' "$assets" >/dev/null
done
if [[ $(jq -r '.isDraft' <<< "$state") == true ]]; then
    gh release edit "$tag" -R "$repo" --draft=false --prerelease --latest=false
fi
