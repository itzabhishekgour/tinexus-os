# tools/boot-tinexus.ps1 -- Tinexus OS QEMU Launcher
$root = Split-Path -Parent $PSScriptRoot
$qemuCmd = Get-Command qemu-system-x86_64.exe -ErrorAction SilentlyContinue
$qemu = if ($qemuCmd) { $qemuCmd.Source } else { Join-Path $env:ProgramFiles "qemu\qemu-system-x86_64.exe" }

if (-not (Test-Path $qemu)) {
    Write-Error "qemu-system-x86_64.exe not found in PATH or $env:ProgramFiles\qemu"
    exit 1
}

Write-Host "==================================================" -ForegroundColor Cyan
Write-Host "       Tinexus OS - Starting QEMU Display         " -ForegroundColor Cyan
Write-Host "==================================================" -ForegroundColor Cyan

# Kill any existing QEMU instance to release file locks
Get-Process -Name "qemu-system-x86_64" -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500

# Clear old logs
$logDir = Join-Path $root "build"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
Remove-Item (Join-Path $logDir "boot_logs.txt") -Force -ErrorAction SilentlyContinue
Remove-Item (Join-Path $logDir "qemu_out.txt") -Force -ErrorAction SilentlyContinue

& $qemu `
  -m 4096 -machine q35,hpet=off,accel=whpx `
  -drive if=pflash,format=raw,readonly=on,file="$root\build\OVMF_CODE.fd" `
  -drive if=pflash,format=raw,file="$root\build\OVMF_VARS.fd" `
  -cdrom "$root\build\Tinexus-x86_64.iso" `
  -boot d -vga virtio `
  -device virtio-keyboard-pci -device virtio-mouse-pci `
  -netdev user,id=net0 -device virtio-net-pci,netdev=net0 `
  -qmp tcp:localhost:4444,server,nowait `
  -display sdl `
  -serial file:"$logDir\boot_logs.txt" 2>&1 | Out-File "$logDir\qemu_out.txt"
