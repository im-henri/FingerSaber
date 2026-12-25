param([switch] $clean, [switch] $help)

if ($help) {
    Write-Output 'Build FingerSaber with QPM2. Use -Clean to rebuild all targets.'
    exit 0
}
$configureArgs = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo', '-S', '.', '-B', 'build')
$buildArgs = @('--build', 'build')
if ($clean) {
    $configureArgs += '--fresh'
    $buildArgs += '--clean-first'
}
& cmake @configureArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& cmake @buildArgs
exit $LASTEXITCODE
