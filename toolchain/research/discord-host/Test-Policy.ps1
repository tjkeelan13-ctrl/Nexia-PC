$ErrorActionPreference = 'Stop'
$files = @(
    'HeadsetLevel.cs','tests/HeadsetLevelCases.cs',
    'ResearchPolicy.cs','tests/NavigationCases.cs','StartupAttempt.cs','tests/StartupCases.cs',
    'PermissionCursor.cs','tests/PermissionCursorCases.cs','PageChoiceInput.cs','tests/PageChoiceCases.cs',
    'DiscordBootState.cs','tests/DiscordBootCases.cs','LabJournal.cs','tests/LabJournalCases.cs'
)
Add-Type -Path @($files | ForEach-Object { Join-Path $PSScriptRoot $_ })
[Nexia.DiscordResearch.NavigationCases]::Main() | Out-Null
[Nexia.DiscordResearch.StartupCases]::Run()
[Nexia.DiscordResearch.PermissionCursorCases]::Run()
[Nexia.DiscordResearch.PageChoiceCases]::Run()
[Nexia.DiscordResearch.DiscordBootCases]::Run()
[Nexia.DiscordResearch.LabJournalCases]::Run()
[Nexia.DiscordResearch.HeadsetLevelCases]::Run()
