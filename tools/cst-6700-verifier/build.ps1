# CST-6700 Verifier 打包脚本
# 用法：在 PowerShell 中执行  .\build.ps1
#      需要先安装依赖：pip install pyusb libusb-package pycryptodome PySide6-Essentials pyinstaller
#
# 只产出一个 exe，界面与命令行共用：
#   dist\CST-6700-Verifier.exe            双击 → 图形界面
#   dist\CST-6700-Verifier.exe --check    带参数 → 命令行
#
# 用 --console 打包以保证命令行能正常输出；图形界面启动后会自己隐藏控制台窗口。

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $here

Write-Host '== 1/3 语法检查 ==' -ForegroundColor Cyan
python -c "import py_compile
for f in ('_lib/paths','_lib/channel','_lib/scan','_lib/ledger','_lib/cp','ui/app','verify_scan','main'):
    py_compile.compile(f + '.py', doraise=True)
print('  OK')"

Write-Host '== 2/3 资源检查 ==' -ForegroundColor Cyan
python verify_scan.py --check

Write-Host '== 3/3 PyInstaller 打包 ==' -ForegroundColor Cyan
python -m PyInstaller --noconfirm --clean --onefile --console `
  --name 'CST-6700-Verifier' `
  --icon 'ui/assets/app.ico' `
  --add-data 'ui/assets;assets' `
  --add-data 'res;res' `
  --add-data 'res/runtime.json;.' `
  --add-data 'res/bundle-manifest.json;.' `
  --add-data '_lib/vendor/a6700_unlock;a6700_unlock' `
  --collect-all 'libusb_package' `
  --paths '.' `
  --hidden-import 'usb.core' `
  --hidden-import 'usb.backend.libusb1' `
  --hidden-import 'Crypto.Cipher.AES' `
  'main.py'

Remove-Item 'build' -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item 'CST-6700-Verifier.spec' -Force -ErrorAction SilentlyContinue

$exe = Get-Item 'dist/CST-6700-Verifier.exe'
Write-Host ("完成：{0}  ({1:N1} MB)" -f $exe.Name, ($exe.Length / 1MB)) -ForegroundColor Green
Write-Host '自检：.\dist\CST-6700-Verifier.exe --check'
Write-Host '界面：.\dist\CST-6700-Verifier.exe'
