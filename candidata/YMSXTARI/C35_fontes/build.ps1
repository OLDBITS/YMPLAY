# Uso: .\build.ps1            -> YMPLAY.COM (V1)
#      .\build.ps1 -Prog mptest -> MPTEST.COM (V2.0: teste da camada de mapper)
#      .\build.ps1 -Prog ymplay2 -> YMPLAY2.COM (V2.3: YM5/YM6, LHA lh5 ou nao, na mapper)  [-Ctb 9..12]
#      .\build.ps1 -Prog lhtest  -> LHTEST.COM  (V2.2: teste do descompactador lh5)
#      .\build.ps1 -Prog ymplay2 -NoTest -> build de PRODUCAO (sem o codigo de teste /T /X; com lh5)
#      .\build.ps1 -Prog ymplay2 -NoLha  -> build de VERIFICACAO (sem lh5, so arquivos sem compactacao; cabe o codigo de teste)
param([string]$Prog = 'ymplay', [int]$Ctb = 9, [switch]$NoLha, [switch]$NoTest, [string[]]$Def = @(), [string]$Layout = 'Novo', [string]$TopSim = '')   # Layout (so ymsxtari): Novo (padrao desde a candidata 18) = dados em 0140h + codigo ate BE00h (docs\PLANO_LAYOUT_PAGINA2.TXT); Antigo = imagem < 7F00h (reproduz a candidata 17); Ctb = LH5_CTB: bits da tabela de literais do lh5 (12 = padrao do formato, menos RAM com 9-10)
$ErrorActionPreference='Stop'
$b='C:\SDCC\bin'
$env:Path = "$b;$env:Path"
$src = Join-Path $PSScriptRoot 'src'
$out = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force $out | Out-Null
Set-Location $out
$extra = @()
if ($Prog -in 'mptest', 'ymplay2', 'lhtest', 'scrtest', 'ymsxtari') { $extra = @('mapper') }
if ($Prog -in 'ymplay2', 'ymsxtari') { $extra += 'fastmath' }
if ($Prog -in 'scrtest', 'ymsxtari') { $extra += 'vdp' }
if ($Prog -eq 'ymsxtari') { $extra += 'dos'; $extra += 'uifx'; $extra += 'opl' }
$cextra = @()
if ($Prog -eq 'lhtest') { $cextra = @('lh5') }
if ($Prog -in 'ymplay2', 'ymsxtari') { $cextra = @($(if ($NoLha) { 'lh5stub' } else { 'lh5' })) }
if ($Prog -in 'scrtest', 'ymsxtari') { $cextra += 'scr' }
if ($Prog -eq 'ymsxtari') { $cextra += 'browse' }   # overlay do BROWSE (area _OVL em C000h)
$sw=[Diagnostics.Stopwatch]::StartNew()
if ($TopSim) {   # Y167: simula um topo de TPA menor (ex.: Expert 3 real = D606h): pilha em (topo - 16h) desde a 1a instrucao; SO PARA TESTE (nunca numa candidata)
	$sp = [Convert]::ToInt32($TopSim, 16) - 0x16
	([IO.File]::ReadAllText("$src\crt0.s") -replace '(?m)^\tcall gsinit', ("`tld sp,#0x{0:X4}`r`n`tcall gsinit" -f $sp)) | Set-Content "$out\crt0_sim.s" -Encoding ASCII
	& $b\sdasz80 -o crt0.rel "$out\crt0_sim.s"
} else { & $b\sdasz80 -o crt0.rel "$src\crt0.s" }
$novo = ($Prog -eq 'ymsxtari' -and $Layout -eq 'Novo')
foreach ($e in $extra) {
	$s = "$src\$e.s"
	if ($novo -and $e -eq 'mapper') { $s = "$out\mapper_mpc.s"; ([IO.File]::ReadAllText("$src\mapper.s") -replace '(?m)^\t\.area _CODE', "`t.area _MPC") | Set-Content $s -Encoding ASCII }   # layout novo: codigo de copia da mapper em area propria (base fixa, fora da pagina 2)
	& $b\sdasz80 -o "$e.rel" $s
}
if ($Prog -eq 'ymsxtari') { & $b\sdasz80 -o fontym.rel "$src\FONTYM.MAC"; & $b\sdasz80 -o font5x7.rel "$src\FONTF02.MAC" }   # FONTYM.MAC: fontes proprias (box, F0h)
$defs = @(); if ($NoTest) { $defs += '-DYM_NOTEST' }; if ($novo) { $defs += '-DLAYOUT_NEW' }
foreach ($x in $Def) { $defs += "-D$x" }
$p3 = @(); if ($Prog -eq 'ymsxtari') { $p3 = @('-DLH5_P3') }   # tabelas do lh5 na pagina 3 (so no YMSXTARI)
foreach ($c in $cextra) { $oc = @(); if ($Prog -eq 'ymsxtari' -and $c -eq 'scr') { $oc = @('--opt-code-size') }
	if ($Prog -eq 'ymsxtari' -and $c -eq 'browse') { $oc = @('--opt-code-size') }   # overlay do BROWSE: so interface   # scr.c (so interface, nao e temporizado): codigo menor
	& $b\sdcc -mz80 "-DLH5_CTB=$Ctb" @p3 @defs @oc -c "$src\$c.c" -o "$c.rel" 2>&1 }
$rels = @('crt0.rel') + (($extra + $cextra) | % { "$_.rel" })
if ($Prog -eq 'ymsxtari') { $rels += 'fontym.rel'; $rels += 'font5x7.rel' }
if ($novo) { & $b\sdasz80 -o layout.rel "$src\layout.s"; $rels += 'layout.rel' }
$defs = @(); if ($NoTest) { $defs += '-DYM_NOTEST' }; if ($novo) { $defs += '-DLAYOUT_NEW' }
foreach ($x in $Def) { $defs += "-D$x" }
$ld = @(); if ($Prog -eq 'ymsxtari') { $ld = @('-Wl-a_OVL=0xC000', '-Wl-a_MPB=0xD3E0', '-Wl-a_FMT=0xC000', '-Wl-a_ENG2=0xD300', '-Wl-a_ENG3=0xD360'); if ($env:YM_OCS) { $ld += '--opt-code-size' } }   # YM_OCS=1: ymsxtari.c com --opt-code-size (experimento de tamanho)
# layout: Antigo = codigo em 0140h e dados logo depois (imagem < 7F00h; overlay guardado em 8000h do arquivo); Novo = dados em 0140h, armazem do overlay em 3200h, mapper em 4400h, codigo em 4600h..BE00h
$codeLoc = '0x0140'; $dataLoc = '0'; $ovStore = 0x8000; $ovTop = 0x8000
if ($Prog -eq 'ymsxtari' -and $novo) { $codeLoc = '0x4600'; $dataLoc = '0x0140'; $ovStore = 0x3200; $ovTop = 0xC000; $ld += '-Wl-a_MPC=0x4400' }
if ($Prog -eq 'ymsxtari') { $ld += ('-Wl-g_ovl_store=0x{0:X4}' -f $ovStore) }
& $b\sdcc -mz80 @defs --no-std-crt0 --code-loc $codeLoc --data-loc $dataLoc @ld @rels "$src\$Prog.c" -o "$Prog.ihx" 2>&1
if ($Prog -eq 'ymsxtari') {
	# .COM = imagem principal (0100h..) + overlay (ligado em C000h; guardado no arquivo em $ovStore: 8000h no layout antigo, 3200h no novo; ovl_unpack o copia para C000h)
	$mem = New-Object 'byte[]' 65536; $has = New-Object 'bool[]' 65536
	foreach ($ln in Get-Content "$Prog.ihx") {
		if ($ln.Length -lt 11 -or $ln[0] -ne ':' -or $ln.Substring(7,2) -ne '00') { continue }
		$n = [Convert]::ToInt32($ln.Substring(1,2),16); $a = [Convert]::ToInt32($ln.Substring(3,4),16)
		for ($i = 0; $i -lt $n; $i++) { $mem[$a+$i] = [Convert]::ToByte($ln.Substring(9+2*$i,2),16); $has[$a+$i] = $true }
	}
	$mainEnd = 0x100; for ($a = $ovTop - 1; $a -ge 0x100; $a--) { if ($has[$a]) { $mainEnd = $a; break } }
	$ovEnd = -1; for ($a = 0xFFFF; $a -ge 0xC000; $a--) { if ($has[$a]) { $ovEnd = $a; break } }
	$ovLen = if ($ovEnd -ge 0) { $ovEnd - 0xC000 + 1 } else { 0 }
	if ($ovLen -gt 4576) { Write-Warning "overlay com $ovLen bytes: passa de 4576 (setor em D1E0h)" }
	if ($novo) { $tot = $mainEnd - 0x100 + 1 } else { $tot = if ($ovLen) { 0x8000 - 0x100 + $ovLen } else { $mainEnd - 0x100 + 1 } }
	$fb = New-Object 'byte[]' $tot
	for ($a = 0x100; $a -le $mainEnd; $a++) { $fb[$a - 0x100] = $mem[$a] }
	for ($k = 0; $k -lt $ovLen; $k++) { $fb[$ovStore - 0x100 + $k] = $mem[0xC000 + $k] }
	[IO.File]::WriteAllBytes("$out\$($Prog.ToUpper()).COM", $fb)
	"layout: $Layout; overlay: $ovLen bytes (limite 4576); imagem principal termina em $('{0:X4}' -f $mainEnd)h"
	if ($novo) {
		# VERIFICACOES (o build nao falha sozinho em erro de ligacao): regioes sem sobreposicao e tudo que a mapper copia ABAIXO de 8000h
		$map = Get-Content "$Prog.map"
		function Sym($n) { foreach ($l in $map) { if ($l -match "^\s+([0-9A-F]{8})\s+$n\s") { return [Convert]::ToInt32($matches[1],16) } }; throw "simbolo $n nao achado no mapa" }
		function Area($n) { foreach ($l in $map) { if ($l -match "^\s*$n\s+([0-9A-F]{8})\s+([0-9A-F]{8})\s+=") { return @([Convert]::ToInt32($matches[1],16), [Convert]::ToInt32($matches[2],16)) } }; throw "area $n nao achada no mapa" }
		$dataEnd = Sym 's__HEAP'; $mpc = Area '_MPC'; $code = Area '_CODE'; $codeEnd = $code[0] + $code[1]
		$err = @()
		if ($dataEnd -gt $ovStore) { $err += ("DATA termina em {0:X4}h, depois do armazem do overlay ({1:X4}h)" -f $dataEnd, $ovStore) }
		if ($ovStore + $ovLen -gt $mpc[0]) { $err += ("armazem do overlay termina em {0:X4}h, depois de _MPC ({1:X4}h)" -f ($ovStore + $ovLen), $mpc[0]) }
		if ($mpc[0] + $mpc[1] -gt 0x4600) { $err += ("_MPC termina em {0:X4}h, depois do codigo (4600h)" -f ($mpc[0] + $mpc[1])) }
		if ($mpc[0] + $mpc[1] -gt 0x8000) { $err += "_MPC passa de 8000h" }
		if ($codeEnd -gt 0xBE00) { $err += ("codigo termina em {0:X4}h (limite BE00h)" -f $codeEnd) }
		foreach ($s in '_mp_init','_mp_alloc','_mp_free','_mp_rd','_mp_rdd','_mp_wr','_mp_wrs') { if ((Sym $s) -ge 0x8000) { $err += "$s em pagina 2" } }
		if ((Sym '_lh5_dtext') + 8192 -gt 0x8000) { $err += 'lh5_dtext toca a pagina 2' }
		foreach ($s in '_item','_tmp64') { if ((Sym $s) -ge 0x8000) { $err += "$s em pagina 2" } }
		if ($err.Count) { $err | % { Write-Error "LAYOUT: $_" -ErrorAction Continue }; throw 'layout novo invalido' }
		"layout novo OK: DATA ate {0:X4}h, armazem {1:X4}h..{2:X4}h, _MPC {3:X4}h..{4:X4}h, codigo {5:X4}h..{6:X4}h (folga ate BE00h: {7} B)" -f $dataEnd, $ovStore, ($ovStore + $ovLen), $mpc[0], ($mpc[0] + $mpc[1]), $code[0], $codeEnd, (0xBE00 - $codeEnd)
	}
} else {
	& $b\sdobjcopy -I ihex -O binary --gap-fill 0 "$Prog.ihx" "$($Prog.ToUpper()).COM"
}
$sw.Stop()
"build: $($sw.ElapsedMilliseconds) ms; $($Prog.ToUpper()).COM = $((Get-Item "$($Prog.ToUpper()).COM").Length) bytes"


