#!/usr/bin/env bash
# Keep independent suite failures visible in the same regression run.
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.." || exit 1

suites=(
  toolchain/nexia/test-host.sh
  toolchain/nexia/test-release.sh
  toolchain/test_gh_diagnostics.sh
  toolchain/test_gh_session_outcome.sh
  toolchain/test_gh_crash_collection.sh
  toolchain/test_gh_launch_capture.sh
  toolchain/test_gh_universal_input.sh
  toolchain/test_gh_injected_messages.sh
  toolchain/test_gh_ui_dashboard.sh
  toolchain/test_gh_console_tools.sh
  toolchain/test_gh_console_storage.sh
  toolchain/test_gh_crash_report_controls.sh
  toolchain/test_gh_nexia_layout.sh
  toolchain/test_gh_ui_motion.sh
  toolchain/test_gh_workshop.sh
  toolchain/test_gh_store_details.sh
  toolchain/test_gh_store_catalog.sh
  toolchain/test_gh_presentation.sh
  toolchain/test_gh_split_compositor.sh
  toolchain/test_gh_pad_roster.sh
  toolchain/test_gh_spill_codec.sh
  toolchain/test_gh_memory_experiment.sh
  toolchain/test_gh_cdn_transport.sh
  toolchain/test_gh_transfer_metrics.sh
  toolchain/test_gh_download_speeds.sh
  toolchain/test_gh_background_download.sh
  toolchain/test_gh_chunk_pipeline.sh
  toolchain/test_gh_guide_downloads.sh
  toolchain/test_gh_download_redraw.sh
  toolchain/test_gh_steam_startup.sh
)
passed=()
failed=()
run_suite() {
  local suite=$1
  shift
  printf '\n=== %s ===\n' "$suite"
  if "$@"; then
    passed+=("$suite")
  else
    failed+=("$suite")
  fi
}
for suite in "${suites[@]}"; do
  run_suite "$suite" bash "$suite"
done
run_suite toolchain/nexia/bench-spill.sh bash toolchain/nexia/bench-spill.sh --self-check
run_suite services/crash-intake/test.mjs node --test services/crash-intake/test.mjs

printf '\nCombined regression results\n'
for suite in "${passed[@]}"; do printf 'PASS %s\n' "$suite"; done
for suite in "${failed[@]}"; do printf 'FAIL %s\n' "$suite"; done
(("${#failed[@]}" == 0))
