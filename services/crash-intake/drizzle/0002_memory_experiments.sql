CREATE TABLE `memory_experiments` (
  `receipt` text PRIMARY KEY NOT NULL,
  `received_at` integer NOT NULL,
  `submitting_package_version` text NOT NULL,
  `status` text NOT NULL,
  `logical_target_bytes` integer NOT NULL,
  `evicted_bytes` integer NOT NULL,
  `verified_bytes` integer NOT NULL,
  `storage_written_bytes` integer NOT NULL,
  `storage_read_bytes` integer NOT NULL,
  `peak_arena_commit_bytes` integer NOT NULL,
  `bookkeeping_bytes` integer NOT NULL,
  `lz4_pages` integer NOT NULL,
  `raw_pages` integer NOT NULL,
  `app_usage_before_bytes` integer NOT NULL,
  `sampled_peak_app_usage_bytes` integer NOT NULL,
  `app_limit_bytes` integer NOT NULL,
  `eviction_ms` integer NOT NULL,
  `restore_ms` integer NOT NULL,
  `slowest_verified_window_us` integer NOT NULL,
  `content_hash` text NOT NULL
);
--> statement-breakpoint
CREATE INDEX `memory_experiments_received_at` ON `memory_experiments` (`received_at`);
