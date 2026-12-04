$ErrorActionPreference = 'Stop'
$files = 'PermissionCursor.cs','tests/PermissionCursorCases.cs','ResearchPolicy.cs','StartupAttempt.cs','tests/NavigationCases.cs','tests/StartupCases.cs'
Add-Type -Path @($files | ForEach-Object { Join-Path $PSScriptRoot $_ })
[Nexia.DiscordResearch.NavigationCases]::Main() | Out-Null
[Nexia.DiscordResearch.StartupCases]::Run()
[Nexia.DiscordResearch.PermissionCursorCases]::Run()
