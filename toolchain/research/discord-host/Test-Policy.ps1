$ErrorActionPreference = 'Stop'
Add-Type -Path @((Join-Path $PSScriptRoot 'ResearchPolicy.cs'), (Join-Path $PSScriptRoot 'tests/NavigationCases.cs'))
[Nexia.DiscordResearch.NavigationCases]::Main() | Out-Null
