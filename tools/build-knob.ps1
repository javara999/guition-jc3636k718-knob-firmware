# Build with the pinned Arduino ESP32 3.3.10 UAC1 IAD fix, without editing the installed core.
param(
  [string]$ArduinoHome = 'C:\ESP32-Knob',
  [string]$OutputDir = ''
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$cli = Join-Path $ArduinoHome 'tools\arduino-cli.exe'
$config = Join-Path $ArduinoHome 'arduino-cli.yaml'
$coreUsb = Join-Path $ArduinoHome 'arduino\data\packages\esp32\hardware\esp32\3.3.10\libraries\USB'
$stageRoot = Join-Path $root 'knob\build\usb-libraries'
$stageUsb = Join-Path $stageRoot 'USB'
$patch = Join-Path $PSScriptRoot 'usb-uac1-iad.patch'
$git = 'C:\Program Files\Git\cmd\git.exe'
if (-not $OutputDir) { $OutputDir = Join-Path $root 'knob\build\patched' }
foreach ($file in @($cli, $config, (Join-Path $coreUsb 'src\USBAudioCard.cpp'), $patch, $git)) {
  if (-not (Test-Path $file)) { throw "Required build dependency not found: $file" }
}
if (Test-Path $stageUsb) { Remove-Item $stageUsb -Recurse -Force }
New-Item -ItemType Directory -Path $stageRoot -Force | Out-Null
Copy-Item $coreUsb -Destination $stageRoot -Recurse
Push-Location $stageUsb
try {
  & $git apply --check $patch
  if ($LASTEXITCODE -ne 0) { throw 'USB audio patch is not compatible with installed ESP32 core' }
  & $git apply $patch
  if ($LASTEXITCODE -ne 0) { throw 'USB audio patch failed' }
} finally {
  Pop-Location
}
$check = Get-Content (Join-Path $stageUsb 'src\USBAudioCard.cpp') -Raw
if (-not $check.Contains('8, 0x0B, _itf_num, 2, 0x01, 0x01, 0x00, str_index')) {
  throw 'IAD descriptor missing from staged USB library'
}
Write-Host "Using patched UAC1 library: $stageUsb"
$log = Join-Path $root 'knob\build\usb-compile.log'
$errLog = Join-Path $root 'knob\build\usb-compile-stderr.log'
$ErrorActionPreference = 'Continue'  # Arduino CLI emits a benign Documents-folder warning on this host.
& $cli compile --config-file $config --fqbn 'esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default,UploadMode=cdc,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,PSRAM=opi' --library $stageUsb --output-dir $OutputDir --verbose (Join-Path $root 'knob') 1> $log 2> $errLog
$rc = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
# Proof that the compiler consumed the staged header / source, not the unpatched core USB library.
$trace = Select-String -Path $log -SimpleMatch (Join-Path $stageUsb 'src\USBAudioCard.cpp') -Quiet
if (-not $trace) { throw "Compiler did not use the patched USB library. Review $log" }
Get-Content $log -Tail 12
if (Test-Path $errLog) { Get-Content $errLog -Tail 5 }
if ($rc -ne 0) { throw "Firmware compile failed ($rc); see $log" }
Write-Host "Build succeeded: $(Join-Path $OutputDir 'knob.ino.bin')"