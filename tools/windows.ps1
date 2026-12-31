param([Parameter(Mandatory)] [string] $prefix, [ValidateSet('x64','arm64ec')] $target = 'x64')
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$arch = 'amd64'
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
if ($target -eq 'arm64ec') {
    $arch = 'arm64'
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=arm64 -host_arch=arm64'
    $env:CFLAGS = '/arm64EC'
    $env:CXXFLAGS = '/arm64EC'
    # Leave headroom for emulated driver and shader compiler calls.
    $env:LDFLAGS = '/STACK:8388608'
} else {
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
}
$lib = Join-Path $prefix Library
$env:PATH = "$lib\bin;$env:PATH;$prefix"
$env:PKG_CONFIG_PATH = "$lib\lib\pkgconfig;$lib\share\pkgconfig"
$env:CMAKE_PREFIX_PATH = $lib
$env:CC = 'cl'
$env:CXX = 'cl'
cmake -S src/vessel_data -B headless -G Ninja -DCMAKE_BUILD_TYPE=Release "-DPython3_EXECUTABLE=$prefix/python.exe"
cmake --build headless --parallel 4
ctest --test-dir headless --no-tests=error --output-on-failure
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DHELM_FULL_CHART=ON -DHELM_RADAR_NETWORK=ON `
    "-DPython3_EXECUTABLE=$prefix/python.exe" "-DOPENSSL_ROOT_DIR=$lib" "-DPKG_CONFIG_EXECUTABLE=$lib/bin/pkg-config.exe"
cmake --build build --parallel 4
if ($target -eq 'arm64ec' -and !(dumpbin /headers build/chartplotter-front-end.exe | Select-String 'ARM64X')) {
    throw 'Expected an Arm64EC executable'
}
ctest --test-dir build --output-on-failure --timeout 90
$app = 'bbn-chartplotter-front-end'
cmake --install build --prefix $app --component helm-runtime
Copy-Item LICENSE $app
& "$prefix/python.exe" tools/package_helm.py $prefix $app $target
cmake -E tar cf "$app-windows-$arch-$($env:GITHUB_RUN_NUMBER).zip" --format=zip -- $app
