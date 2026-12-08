# Uso: .\disponibilizar.ps1 [-Com caminho\YMSXTARI.COM] [-Dest SDCC] [-Img C:\FTP\hd4gmsx.dsk]
# Importa a versao na imagem do USUARIO (padrao: C:\FTP\hd4gmsx.dsk, pasta \SDCC, pedido do usuario em 2026-11-03: "nao precisamos usar sua copia do HD")
# e regera teste\ui\abrir_openmsx.bat. RECUSA se algum openMSX estiver com essa imagem aberta (nao se grava em imagem em uso).
# Depois a sessao abre o openMSX UMA vez pelo Terminal do app (run_in_terminal), para a janela aparecer na sessao do usuario.
param([string]$Com = "$PSScriptRoot\candidata\YMSXTARI\YMSXTARI.COM", [string]$Dest = 'SDCC\YMSXTARI', [string]$Img = 'C:\FTP\hd4gmsx.dsk')
$imgEmUso = Get-CimInstance Win32_Process -Filter "Name='openmsx.exe'" | ? { $_.CommandLine -like "*$Img*" }
if ($imgEmUso) { throw "o openMSX (PID $($imgEmUso.ProcessId)) esta com $Img aberta: feche-o antes (nao gravo em imagem em uso)" }
$nome = Split-Path $Com -Leaf
$tmpd = "$env:TEMP\dispo_arq"; New-Item -ItemType Directory -Force $tmpd | Out-Null; Copy-Item $Com "$tmpd\$nome" -Force
$comTcl = ("$tmpd\$nome") -replace '\\','/'
$tcl = "$env:TEMP\dispo_import.tcl"
@"
set old_vol `$master_volume
set master_volume 0
proc w {t} { after time `$t [info coroutine]; yield }
proc go {} {
    diskmanipulator chdir hda1 /
    foreach p {$($Dest -replace '[\\/]',' ')} {
        catch {diskmanipulator mkdir hda1 `$p}
        diskmanipulator chdir hda1 `$p
    }
    catch {diskmanipulator delete hda1 $nome}
    diskmanipulator import hda1 {$comTcl}
    w 1
    set ::master_volume `$::old_vol
    exit
}
coroutine goco go
"@ | Set-Content $tcl -Encoding ASCII
$pr = Start-Process 'C:\Program Files\openMSX\openmsx.exe' -PassThru -ArgumentList '-machine','CIEL_Expert-Turbo','-ext','ram1mb','-ext','moonsound','-ext','SunriseIDE_Nextor','-hda',"`"$Img`"",'-script',"`"$tcl`""
for ($i = 0; $i -lt 40 -and -not $pr.HasExited; $i++) { Start-Sleep 2 }
if (-not $pr.HasExited) { Stop-Process -Id $pr.Id -Force }
"@echo off`r`nstart `"`" `"C:\Program Files\openMSX\openmsx.exe`" -machine CIEL_Expert-Turbo -ext ram1mb -ext moonsound -ext SunriseIDE_Nextor -hda `"$Img`"`r`n" | Set-Content "$PSScriptRoot\teste\ui\abrir_openmsx.bat" -Encoding ASCII
"Importado: $Com -> \$Dest\$nome em $Img (abrir: teste\ui\abrir_openmsx.bat)"

# CONFERENCIA (leitura crua da imagem, sem openMSX): o arquivo tem de estar em \<Dest>\<Nome> com o tamanho do .COM
$py = @"
import struct, sys
img, dest, nome, tam = sys.argv[1], sys.argv[2].upper(), sys.argv[3].upper(), int(sys.argv[4])
f = open(img, 'rb'); PART = 1
def rd(l, n=1): f.seek(l*512); return f.read(512*n)
b = rd(PART); bps, spc, res, nf, rootn = struct.unpack_from('<HBHBH', b, 11); spf = struct.unpack_from('<H', b, 22)[0]
fat0 = PART + res; root = fat0 + nf*spf; data = root + rootn*32//512
csec = lambda c: data + (c-2)*spc
def ents(l, n):
    for s in range(n):
        sec = rd(l+s)
        for k in range(16):
            e = sec[k*32:k*32+32]
            if e[0] == 0: return
            if e[0] != 0xE5 and e[11] != 0x0F: yield e
nm = lambda e: (e[:8].decode('latin1').strip() + ('.' + e[8:11].decode('latin1').strip() if e[8:11].strip() else '')).upper()
lst = list(ents(root, rootn*32//512)); c = 0
for p in dest.replace('/', '\\').split('\\'):
    d = [e for e in lst if nm(e) == p and (e[11] & 0x10)]
    if not d: print('ERRO: pasta', p, 'nao achada'); sys.exit(1)
    c = struct.unpack_from('<H', d[0], 26)[0]; lst = list(ents(csec(c), 8))
a = [e for e in lst if nm(e) == nome and not (e[11] & 0x10)]
if not a: print('ERRO: arquivo', nome, 'NAO esta em \\' + dest); sys.exit(1)
t = struct.unpack_from('<I', a[0], 28)[0]
print('OK: \\%s\\%s = %d bytes%s' % (dest, nome, t, '' if t == tam else ' (DIFERENTE do .COM de %d!)' % tam)); sys.exit(0 if t == tam else 1)
"@
python -I -c $py $Img $Dest $nome ((Get-Item $Com).Length)