#!/usr/bin/env bash
# Keep independent suite failures visible in the same regression run.
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1

suites=(
  toolchain/nexia/test-host.sh
  toolchain/test_gh_diagnostics.sh
  toolchain/test_gh_universal_input.sh
  toolchain/test_gh_injected_messages.sh
  toolchain/test_gh_ui_dashboard.sh
  toolchain/test_gh_presentation.sh
  toolchain/test_gh_spill_codec.sh
)
passed=()
failed=()
for suite in "${suites[@]}"; do
  printf '\n=== %s ===\n' "$suite"
  if bash "$suite"; then
    passed+=("$suite")
  else
    failed+=("$suite")
  fi
done

printf '\nCombined regression results\n'
for suite in "${passed[@]}"; do printf 'PASS %s\n' "$suite"; done
for suite in "${failed[@]}"; do printf 'FAIL %s\n' "$suite"; done
(("${#failed[@]}" == 0))
