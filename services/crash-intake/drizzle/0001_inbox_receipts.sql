CREATE TABLE `launch_checkpoints` (
	`run_hash` text PRIMARY KEY NOT NULL,
	`received_at` integer NOT NULL,
	`closed` integer NOT NULL,
	`package_version` text,
	`title` text,
	`phase` text,
	`architecture` text
);
--> statement-breakpoint
CREATE INDEX `launch_checkpoints_received_at` ON `launch_checkpoints` (`received_at`);--> statement-breakpoint
ALTER TABLE `reports` ADD `receipt` text;--> statement-breakpoint
ALTER TABLE `reports` ADD `content_hash` text;--> statement-breakpoint
ALTER TABLE `reports` ADD `events` text;--> statement-breakpoint
CREATE UNIQUE INDEX `reports_receipt` ON `reports` (`receipt`);