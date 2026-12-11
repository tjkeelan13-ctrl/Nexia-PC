CREATE TABLE `discord_lab_reports` (
	`receipt` text PRIMARY KEY NOT NULL,
	`received_at` integer NOT NULL,
	`package_version` text NOT NULL,
	`events` text NOT NULL,
	`content_hash` text NOT NULL
);
--> statement-breakpoint
CREATE INDEX `discord_lab_reports_received_at` ON `discord_lab_reports` (`received_at`);