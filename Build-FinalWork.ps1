param(
  [string]$KeilRoot = (Join-Path $PSScriptRoot '..\K5')
)

$ErrorActionPreference = 'Stop'
$keil = (Get-Item -LiteralPath $KeilRoot).FullName
$root = (Get-Item -LiteralPath $PSScriptRoot).FullName
$buildDir = Join-Path $root 'MDK-ARM\Build'
$objDir = Join-Path $buildDir 'Obj'
New-Item -ItemType Directory -Path $objDir -Force | Out-Null

$keilJunction = $null
$projJunction = $null
$prevInc = $env:ARMCC5INC
$prevLib = $env:ARMCC5LIB

try {
  # ARM Compiler 5 需要纯 ASCII 路径加载标准库头文件、库文件与源文件
  if ($keil -match '[^\x00-\x7F]') {
    $keilJunction = Join-Path $env:TEMP ('fw-keil-' + [Guid]::NewGuid().ToString('N').Substring(0, 6))
    New-Item -ItemType Junction -Path $keilJunction -Target $keil | Out-Null
    $keil = $keilJunction
  }
  if ($root -match '[^\x00-\x7F]') {
    $projJunction = Join-Path $env:TEMP ('fw-proj-' + [Guid]::NewGuid().ToString('N').Substring(0, 6))
    New-Item -ItemType Junction -Path $projJunction -Target $root | Out-Null
    $root = $projJunction
  }

  $env:ARMCC5INC = Join-Path $keil 'ARM\ARMCC\include'
  $env:ARMCC5LIB = Join-Path $keil 'ARM\ARMCC\lib'

  $armcc   = Join-Path $keil 'ARM\ARMCC\bin\armcc.exe'
  $armasm  = Join-Path $keil 'ARM\ARMCC\bin\armasm.exe'
  $armlink = Join-Path $keil 'ARM\ARMCC\bin\armlink.exe'
  $fromelf = Join-Path $keil 'ARM\ARMCC\bin\fromelf.exe'

  $mdkDir   = Join-Path $root 'MDK-ARM'
  $outBuild = Join-Path $mdkDir 'Build'
  $outObj   = Join-Path $outBuild 'Obj'

  $includes = @(
    "-I$root\Inc",
    "-I$root\Drivers\STM32F4xx_HAL_Driver\Inc",
    "-I$root\Drivers\STM32F4xx_HAL_Driver\Inc\Legacy",
    "-I$root\Drivers\CMSIS\Include",
    "-I$root\Drivers\CMSIS\Device\ST\STM32F4xx\Include"
  )

  # 严格 Level 0 (-O0) + C99 + MicroLIB + 宏定义（与 FinalWork.uvprojx 完全一致）
  $cflags = @(
    '--c99', '-c', '--cpu', 'Cortex-M4.fp', '-D__MICROLIB', '-g', '-O0',
    '--apcs=interwork', '--split_sections',
    '-DUSE_HAL_DRIVER', '-DSTM32F407xx'
  ) + $includes

  $cFiles = @(
    'Src\main.c',
    'Src\app_fsm.c',
    'Src\stm32f4xx_it.c',
    'Src\stm32f4xx_hal_msp.c',
    'Src\safe_data.c',
    'Src\boot_mgr.c',
    'Src\sys_power.c',
    'Src\anti_attack.c',
    'Src\hw_io.c',
    'Drivers\CMSIS\Device\ST\STM32F4xx\Source\Templates\system_stm32f4xx.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rcc.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rcc_ex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_gpio.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_cortex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_dma.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_dma_ex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_pwr.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_pwr_ex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_flash.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_flash_ex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_adc.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_adc_ex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_i2c.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_i2c_ex.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_uart.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_iwdg.c',
    'Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rng.c'
  )

  $objs = @()

  # 1. 汇编启动文件
  $startupSrc = Join-Path $mdkDir 'startup_stm32f407xx.s'
  $startupObj = Join-Path $outObj 'startup_stm32f407xx.o'
  Write-Host "assembling startup_stm32f407xx.s..."
  & $armasm --cpu Cortex-M4.fp -g --apcs=interwork --pd "__MICROLIB SETA 1" $startupSrc -o $startupObj
  if ($LASTEXITCODE -ne 0) { throw "armasm failed ($LASTEXITCODE)" }
  $objs += $startupObj

  # 2. 编译所有 C 文件 (Level 0)
  foreach ($rel in $cFiles) {
    $src = Join-Path $root $rel
    $base = [IO.Path]::GetFileNameWithoutExtension($rel)
    $obj = Join-Path $outObj ($base + '.o')
    Write-Host "compiling $rel..."
    & $armcc @cflags $src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "armcc failed on $rel ($LASTEXITCODE)" }
    $objs += $obj
  }

  # 3. 链接 (使用 FinalWork.sct 分散加载脚本，包含 RW_NOINIT 热启动保留段)
  $sct = Join-Path $mdkDir 'FinalWork.sct'
  $axf = Join-Path $outBuild 'FinalWork.axf'
  $map = Join-Path $outBuild 'FinalWork.map'
  $hex = Join-Path $outBuild 'FinalWork.hex'
  $bin = Join-Path $outBuild 'FinalWork.bin'

  Write-Host "linking FinalWork.axf..."
  & $armlink --cpu Cortex-M4.fp --library_type=microlib --strict `
    --scatter $sct --summary_stderr --info summarysizes --map --xref --callgraph --symbols `
    --info sizes --info totals --info unused --info veneers `
    --diag_suppress=L6329 --list $map -o $axf @objs
  if ($LASTEXITCODE -ne 0) { throw "armlink failed ($LASTEXITCODE)" }

  # 4. 生成 HEX 与 BIN 烧录固件
  & $fromelf --i32combined --output $hex $axf
  if ($LASTEXITCODE -ne 0) { throw "fromelf hex failed ($LASTEXITCODE)" }
  & $fromelf --bin --output $bin $axf
  if ($LASTEXITCODE -ne 0) { throw "fromelf bin failed ($LASTEXITCODE)" }

  Write-Host "Build SUCCEEDED: $axf / $hex / $bin"
}
finally {
  $env:ARMCC5INC = $prevInc
  $env:ARMCC5LIB = $prevLib
  if ($keilJunction -and (Test-Path $keilJunction)) { [IO.Directory]::Delete($keilJunction) }
  if ($projJunction -and (Test-Path $projJunction)) { [IO.Directory]::Delete($projJunction) }
}
