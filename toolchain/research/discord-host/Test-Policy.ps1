$ErrorActionPreference = 'Stop'
$files = 'LabJournal.cs','tests/LabJournalCases.cs','PageChoiceInput.cs','tests/PageChoiceCases.cs','PermissionCursor.cs','tests/PermissionCursorCases.cs','ResearchPolicy.cs','StartupAttempt.cs','tests/NavigationCases.cs','tests/StartupCases.cs'
Add-Type -Path @($files | ForEach-Object { Join-Path $PSScriptRoot $_ })
[Nexia.DiscordResearch.NavigationCases]::Main() | Out-Null
[Nexia.DiscordResearch.StartupCases]::Run()
[Nexia.DiscordResearch.PermissionCursorCases]::Run()
[Nexia.DiscordResearch.PageChoiceCases]::Run()
[Nexia.DiscordResearch.LabJournalCases]::Run()
