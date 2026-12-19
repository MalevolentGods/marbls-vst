# SPDX-License-Identifier: AGPL-3.0-only
# Set one fallback folder for collected media before opening a moved Set.
[CmdletBinding(DefaultParameterSetName='Select')]
param(
    [Parameter(Mandatory,Position=0,ParameterSetName='Select')][string]$Project,
    [Parameter(Mandatory,ParameterSetName='Clear')][switch]$Clear
)
$ErrorActionPreference='Stop'
$folder=Join-Path $env:APPDATA 'Malevolent Gods\MARBLS'
$preference=Join-Path $folder 'project-folder.txt'
if ($Clear) {
    if (Test-Path -LiteralPath $preference -PathType Leaf) { Remove-Item -LiteralPath $preference }
    return
}
$root=Get-Item -LiteralPath $Project
if (!$root.PSIsContainer -or !$root.Parent -or $root.FullName -notmatch '^[A-Za-z]:\\') {
    throw 'Select a local project directory on a drive letter.'
}
foreach ($item in $root,(Get-Item -LiteralPath (Join-Path $root.FullName 'Samples')),
                     (Get-Item -LiteralPath (Join-Path $root.FullName 'Samples\MARBLS'))) {
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Select the project containing regular Samples and MARBLS folders.'
    }
}
[IO.Directory]::CreateDirectory($folder) | Out-Null
$temp=Join-Path $folder ([IO.Path]::GetRandomFileName())
[IO.File]::WriteAllText($temp,$root.FullName,[Text.UTF8Encoding]::new($false))
if ([IO.File]::Exists($preference)) { [IO.File]::Replace($temp,$preference,[NullString]::Value) }
else { [IO.File]::Move($temp,$preference) }
Write-Output "MARBLS will check $($root.FullName) for missing project media on the next Set load."
