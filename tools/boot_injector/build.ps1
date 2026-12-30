param(
    [switch]$Debug
)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

if ($Debug) {
    pyinstaller --noconfirm --clean --onefile --console `
        --name R5_ML_BootInjector_debug --workpath build_debug --distpath dist_debug --specpath build_debug `
        r5_boot_injector.py
    exit $LASTEXITCODE
}

pyinstaller --noconfirm --clean --onefile --windowed --uac-admin `
    --name R5_ML_BootInjector --icon assets.ico `
    --version-file version_info.txt --add-data "assets.ico;." `
    r5_boot_injector.py
exit $LASTEXITCODE
