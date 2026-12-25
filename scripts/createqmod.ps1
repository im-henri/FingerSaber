Param(
    [Parameter(Mandatory=$false)]
    [String] $qmodName="",

    [Parameter(Mandatory=$false)]
    [String] $buildDir="./build",

    [Parameter(Mandatory=$false)]
    [Switch] $help
)

if ($help) {
    Write-Output 'Package a built FingerSaber library with QPM2. Use -QmodName to change the output name.'
    exit 0
}
if (!$qmodName) { $qmodName = 'FingerSaber' }
& qpm2 qmod zip --skip_build --include_dirs $buildDir "$qmodName.qmod"
exit $LASTEXITCODE
