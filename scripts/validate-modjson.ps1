$ErrorActionPreference = 'Stop'
& qpm2 qmod manifest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$mod = Get-Content -LiteralPath ./mod.json -Raw | ConvertFrom-Json
$package = Get-Content -LiteralPath ./qpm2.json -Raw | ConvertFrom-Json
if ($mod.id -ne $package.id -or $mod.version -ne $package.version -or
    $mod.modloader -ne 'Scotland2' -or $mod.packageVersion -ne '1.47.0_38915' -or
    $mod.modFiles.Count -ne 1 -or $mod.modFiles[0] -ne 'libfingersaber.so' -or
    $mod.lateModFiles.Count -ne 0) {
    throw 'The QMOD manifest must match the FingerSaber package and load early on Beat Saber 1.47.'
}
