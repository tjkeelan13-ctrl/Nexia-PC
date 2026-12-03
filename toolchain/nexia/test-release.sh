#!/usr/bin/env bash
# Exercise the release controller locally. Every GitHub operation goes to a test double.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/bin" "$work/assets"
export GITHUB_REPOSITORY=example/nexia MSIX_VERSION=0.1.2.19
export RELEASE_FIXTURE="$work" PATH="$work/bin:$PATH"

git init --quiet "$work/repo"
cd "$work/repo"
git config user.name Fixture
git config user.email fixture@example.invalid
printf '# Changelog\n\n## Experimental integration builds\n\n- Earlier change.\n' >CHANGELOG.md
git add CHANGELOG.md
git commit --quiet -m earlier
git tag v0.1.2.18
printf '\n- New controller option. [Bindings](docs/input.md)\n' >>CHANGELOG.md
git commit -qam controls
RELEASE_COMMIT=$(git rev-parse HEAD)
export RELEASE_COMMIT
python3 "$root/toolchain/nexia/release-notes.py" "$MSIX_VERSION" "$RELEASE_COMMIT" "$GITHUB_REPOSITORY" 119 "$work/notes"
grep -Fq 'Changes since 0.1.2.18' "$work/notes"
grep -Fq "https://github.com/$GITHUB_REPOSITORY/blob/$RELEASE_COMMIT/docs/input.md" "$work/notes"
if grep -Fq 'Earlier change' "$work/notes"; then exit 1; fi

git archive HEAD --format=zip --output="$work/assets/Nexia-PC-source.zip"
cd "$work/assets"
msix="Nexia-PC-$MSIX_VERSION-x64-test.msix"
printf 'source fixture' >"$msix"
printf 'certificate fixture' >Nexia-PC-test.cer
printf 'source fixture' >zlib-1.3.1.tar.gz
sha256sum "$msix" >SHA256SUMS.txt
printf 'Source commit: %s\nPackage version: %s\n' "$RELEASE_COMMIT" "$MSIX_VERSION" >BUILD-SOURCE.txt

cat >"$work/bin/gh" <<'GH'
#!/usr/bin/env bash
set -euo pipefail
case "$1 $2" in
  'release view') cat "$RELEASE_FIXTURE/release.json" 2>/dev/null ;;
  'api --method') echo "$RELEASE_COMMIT" >"$RELEASE_FIXTURE/tag" ;;
  "api repos/$GITHUB_REPOSITORY/git/matching-refs/tags/v$MSIX_VERSION")
    if [[ -s "$RELEASE_FIXTURE/tag" ]]; then echo "refs/tags/v$MSIX_VERSION"; fi ;;
  "api repos/$GITHUB_REPOSITORY/commits/refs/tags/v$MSIX_VERSION") cat "$RELEASE_FIXTURE/tag" ;;
  'release create'|'release edit'|'release upload') echo "$2" >>"$RELEASE_FIXTURE/actions" ;;
  *) echo "Unexpected gh invocation" >&2; exit 1 ;;
esac
GH
chmod +x "$work/bin/gh"
publish() { bash "$root/toolchain/nexia/publish-release.sh" "$work/assets" "$work/notes"; }
publish
diff -u <(printf 'create\nupload\nedit\n') "$work/actions"

: >"$work/actions"
printf '%040d\n' 0 >"$work/tag"
if publish; then echo 'Accepted a tag pointing at another commit' >&2; exit 1; fi
test ! -s "$work/actions"
echo "$RELEASE_COMMIT" >"$work/tag"
jq -n --arg sha "$RELEASE_COMMIT" --args '{targetCommitish:$sha,isDraft:false,assets:($ARGS.positional|map({name:.,size:1}))}' -- * >"$work/release.json"
publish
test ! -s "$work/actions"
git -C "$work/repo" archive HEAD^ --format=zip --output="$work/assets/Nexia-PC-source.zip"
if publish; then echo 'Accepted source from another commit' >&2; exit 1; fi
test ! -s "$work/actions"
echo 'PASS release changelog, fresh tag, tag conflict, retry, corresponding source'
