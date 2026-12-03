CREATE TABLE `reports` (
	`id` integer PRIMARY KEY NOT NULL,
	`received_at` integer NOT NULL,
	`package_version` text NOT NULL,
	`title` text NOT NULL,
	`outcome` text NOT NULL,
	`phase` text NOT NULL,
	`architecture` text NOT NULL,
	`reason` text NOT NULL,
	`exit_code` integer,
	`exception_code` integer,
	`missing_api` integer NOT NULL,
	CONSTRAINT "missing_api_boolean" CHECK("reports"."missing_api" IN (0, 1))
);
--> statement-breakpoint
CREATE INDEX `reports_received_at` ON `reports` (`received_at`);