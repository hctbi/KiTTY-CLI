# Build script for KiTTY CLI native Windows executable (CMD / PowerShell / Windows Terminal)
# Run from KiTTY-0.76.1.13:  powershell -ExecutionPolicy Bypass -File native-cli/build-win.ps1
param(
    [switch]$Clean
)
$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$BaseDir = Split-Path -Parent $ScriptDir
$PuttySrc = Join-Path $BaseDir "0.76_My_PuTTY"
$VtermDir = Join-Path $ScriptDir "third_party\libvterm"
$BuildDir = Join-Path $ScriptDir "build-win"
$PuttyWork = Join-Path $BuildDir "putty"
$ObjDir = Join-Path $BuildDir "obj"
$OutExe = Join-Path $ScriptDir "kitty-cli.exe"
$KtyExe = Join-Path $ScriptDir "kty.exe"

if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Recurse -Force $BuildDir
}

New-Item -ItemType Directory -Force -Path $PuttyWork, (Join-Path $PuttyWork "windows"), (Join-Path $PuttyWork "charset"), $ObjDir | Out-Null

# Prepare editable copy of 0.76_My_PuTTY sources (never mutate versioned sources in place)
$Marker = Join-Path $PuttyWork ".prepared"
if (-not (Test-Path $Marker)) {
    Write-Host "Preparing Windows PuTTY/KiTTY backend sources..."
    Copy-Item (Join-Path $PuttySrc "*.c") $PuttyWork -Force
    Copy-Item (Join-Path $PuttySrc "*.h") $PuttyWork -Force
    Copy-Item (Join-Path $PuttySrc "windows\*.c") (Join-Path $PuttyWork "windows") -Force
    Copy-Item (Join-Path $PuttySrc "windows\*.h") (Join-Path $PuttyWork "windows") -Force
    Copy-Item (Join-Path $PuttySrc "charset\*.c") (Join-Path $PuttyWork "charset") -Force
    Copy-Item (Join-Path $PuttySrc "charset\*.h") (Join-Path $PuttyWork "charset") -Force

    # Fix noterm.c include path if needed
    $notermPath = Join-Path $PuttyWork "noterm.c"
    $noterm = Get-Content -Raw $notermPath
    if ($noterm.Contains("terminal/terminal.h")) {
        $noterm = $noterm.Replace("terminal/terminal.h", "terminal.h")
        Set-Content -NoNewline -Path $notermPath -Value $noterm
    }

    # Fix rxvt_homeend type without MOD_PERSO (same as Unix build.sh)
    $puttyHPath = Join-Path $PuttyWork "putty.h"
    $ph = Get-Content -Raw $puttyHPath
    if ($ph.Contains("X(INT, NONE, rxvt_homeend)")) {
        $ph = $ph.Replace("X(INT, NONE, rxvt_homeend)", "X(BOOL, NONE, rxvt_homeend)")
        Set-Content -NoNewline -Path $puttyHPath -Value $ph
    }

    # Fix winstore.c unguarded MOD_PERSO check
    $winstorePath = Join-Path $PuttyWork "windows\winstore.c"
    $ws = Get-Content -Raw $winstorePath
    if ($ws.Contains('if( get_param("INIFILE")==SAVEMODE_DIR ) {')) {
        $ws = $ws.Replace('if( get_param("INIFILE")==SAVEMODE_DIR ) {', 'if( 0 ) {')
        Set-Content -NoNewline -Path $winstorePath -Value $ws
    }

    # Apply Windows wincons prompt behavior (matching win-weak-crypto-enter.patch & win-unknown-host-enter.patch)
    $winconsPath = Join-Path $PuttyWork "windows\wincons.c"
    $wc = Get-Content -Raw $winconsPath
    if (-not $wc.Contains("Y/n, Enter to accept")) {
        $wc = $wc.Replace(
            "fputs(console_continue_prompt, stderr);",
            'fputs("Continue with connection? (Y/n, Enter to accept) ", stderr);'
        )
        # Only replace the first occurrence (weak crypto primitive)
        $idx = $wc.IndexOf("console_confirm_weak_crypto_primitive")
        if ($idx -ge 0) {
            $subIdx = $wc.IndexOf("if (line[0] == 'y' || line[0] == 'Y')", $idx)
            if ($subIdx -ge 0) {
                $oldCond = "if (line[0] == 'y' || line[0] == 'Y')"
                $newCond = "if (i > 0 && (line[0] == 'y' || line[0] == 'Y' || line[0] == '\n' || line[0] == '\r'))"
                $wc = $wc.Substring(0, $subIdx) + $newCond + $wc.Substring($subIdx + $oldCond.Length)
            }
        }
    }
    if (-not $wc.Contains("Enter/n connects once")) {
        $wc = $wc.Replace(
            "intro = hk_absentmsg_interactive_intro;",
            'intro = "Compare the fingerprint with a trusted source.\n";'
        )
        $wc = $wc.Replace(
            "prompt = hk_absentmsg_interactive_prompt;",
            'prompt = "Trust host key? (y saves, Enter/n connects once, q cancels, i for details) ";'
        )
        $anchor = "if (line[0] != '\0' && line[0] != '\r' && line[0] != '\n' &&"
        $insert = @"
if (ret == 1) {
        if (line[0] == 'y' || line[0] == 'Y') {
            store_host_key(host, port, keytype, keystr);
        } else if (line[0] != '\r' && line[0] != '\n' &&
                   line[0] != 'n' && line[0] != 'N') {
            fputs(console_abandoned_msg, stderr);
            return 0;
        }
        return 1;
    }
    $anchor
"@
        $wc = $wc.Replace($anchor, $insert)
    }
    Set-Content -NoNewline -Path $winconsPath -Value $wc
    Set-Content -Path $Marker -Value "ok"
}

$CC = "gcc"
$PuttyFlags = @(
    "-O2", "-std=gnu99", "-D_WINDOWS", "-DWIN32S_COMPAT",
    "-D_NO_OLDNAMES", "-D__USE_MINGW_ANSI_STDIO=1",
    "-DNO_MULTIMON", "-DNO_HTMLHELP", "-D_WIN32_IE=0x0500",
    "-I$PuttyWork", "-I$PuttyWork\charset", "-I$PuttyWork\windows"
)

$PuttySources = @(
    "agentf.c", "aqsync.c", "be_all_s.c", "be_misc.c", "callback.c", "clicons.c",
    "cmdline.c", "conf.c", "console.c", "cproxy.c", "ecc.c", "errsock.c",
    "ldisc.c", "logging.c", "mainchan.c", "marshal.c", "memory.c", "misc.c", "miscucs.c",
    "mpint.c", "noterm.c", "nullplug.c", "pgssapi.c", "pinger.c",
    "portfwd.c", "proxy.c", "raw.c", "rlogin.c", "sessprep.c", "settings.c", "ssh.c",
    "ssh1bpp.c", "ssh1censor.c", "ssh1connection.c", "ssh1connection-client.c", "ssh1login.c",
    "ssh2bpp.c", "ssh2bpp-bare.c", "ssh2censor.c", "ssh2connection.c", "ssh2connection-client.c",
    "ssh2kex-client.c", "ssh2transhk.c", "ssh2transport.c", "ssh2userauth.c",
    "sshaes.c", "ssharcf.c", "sshargon2.c", "sshauxcrypt.c", "sshblake2.c", "sshblowf.c",
    "sshccp.c", "sshcommon.c", "sshcrc.c", "sshcrcda.c", "sshdes.c", "sshdh.c", "sshdss.c",
    "sshecc.c", "sshgssc.c", "sshhmac.c", "sshmac.c", "sshmd5.c", "sshprng.c", "sshpubk.c",
    "sshrand.c", "sshrsa.c", "sshsh256.c", "sshsh512.c", "sshsha.c", "sshsha3.c", "sshshare.c",
    "sshutils.c", "sshverstring.c", "sshzlib.c", "stripctrl.c", "supdup.c",
    "telnet.c", "timing.c", "tree234.c", "utils.c", "version.c", "wcwidth.c", "wildcard.c",
    "windows\wincapi.c", "windows\wincliloop.c", "windows\wincons.c", "windows\windefs.c",
    "windows\wingss.c", "windows\winhandl.c", "windows\winhsock.c", "windows\winmisc.c",
    "windows\winmiscs.c", "windows\winnet.c", "windows\winnohlp.c", "windows\winnoise.c",
    "windows\winnojmp.c", "windows\winnpc.c", "windows\winnps.c", "windows\winpgntc.c",
    "windows\winproxy.c", "windows\winsecur.c", "windows\winselcli.c", "windows\winser.c",
    "windows\winshare.c", "windows\winstore.c", "windows\wintime.c", "windows\winucs.c",
    "windows\winx11.c", "x11fwd.c"
)

function Compile-IfNeeded {
    param([string]$Src, [string]$Obj, [string[]]$Flags, [switch]$Always)
    if ($Always -or -not (Test-Path $Obj) -or ((Get-Item $Src).LastWriteTimeUtc -gt (Get-Item $Obj).LastWriteTimeUtc)) {
        & $CC @Flags -c $Src -o $Obj
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $Src" }
    }
}

$AllObjects = [System.Collections.Generic.List[string]]::new()

Write-Host "Compiling Windows Plink backend..."
foreach ($rel in $PuttySources) {
    $src = Join-Path $PuttyWork $rel
    $objName = ($rel -replace '[\\/\.]', '_') + ".o"
    $obj = Join-Path $ObjDir $objName
    Compile-IfNeeded -Src $src -Obj $obj -Flags $PuttyFlags
    $AllObjects.Add($obj)
}

# Compile winplink.c with main renamed to kitty_backend_main
$backendObj = Join-Path $ObjDir "kitty_backend.o"
Compile-IfNeeded -Src (Join-Path $PuttyWork "windows\winplink.c") -Obj $backendObj -Flags ($PuttyFlags + @("-Dmain=kitty_backend_main"))
$AllObjects.Add($backendObj)

Write-Host "Compiling bundled libvterm..."
$VtermFlags = @("-O2", "-std=c99", "-I$VtermDir\include", "-I$VtermDir\src")
$VtermSources = @("encoding.c", "keyboard.c", "mouse.c", "parser.c", "pen.c", "screen.c", "state.c", "unicode.c", "vterm.c")
foreach ($vf in $VtermSources) {
    $src = Join-Path $VtermDir "src\$vf"
    $obj = Join-Path $ObjDir ("vterm_" + ($vf -replace '\.c$', '.o'))
    Compile-IfNeeded -Src $src -Obj $obj -Flags $VtermFlags
    $AllObjects.Add($obj)
}

Write-Host "Compiling KiTTY CLI UI and syntax..."
$SyntaxObj = Join-Path $ObjDir "kitty_syntax.o"
Compile-IfNeeded -Src (Join-Path $BaseDir "kitty_syntax.c") -Obj $SyntaxObj -Flags $PuttyFlags -Always
$AllObjects.Add($SyntaxObj)

$UiFlags = @(
    "-O2", "-std=gnu99", "-Wall", "-Wextra",
    "-D_WINDOWS", "-D_WIN32_WINNT=0x0A00", "-D__USE_MINGW_ANSI_STDIO=1",
    "-I$PuttyWork", "-I$PuttyWork\charset", "-I$PuttyWork\windows",
    "-I$BaseDir", "-I$ScriptDir", "-I$VtermDir\include"
)

$UiObj = Join-Path $ObjDir "kitty_ui.o"
Compile-IfNeeded -Src (Join-Path $ScriptDir "main.c") -Obj $UiObj -Flags $UiFlags -Always
$AllObjects.Add($UiObj)

$PopupObj = Join-Path $ObjDir "kitty_popup_win.o"
Compile-IfNeeded -Src (Join-Path $ScriptDir "popup_win.c") -Obj $PopupObj -Flags $UiFlags -Always
$AllObjects.Add($PopupObj)

$PlatObj = Join-Path $ObjDir "kitty_platform_win.o"
Compile-IfNeeded -Src (Join-Path $ScriptDir "platform_win.c") -Obj $PlatObj -Flags $UiFlags -Always
$AllObjects.Add($PlatObj)

Write-Host "Linking $OutExe..."
$LinkLibs = @(
    "-static-libgcc",
    "-lws2_32", "-ladvapi32", "-luser32", "-lkernel32",
    "-lcomctl32", "-lcomdlg32", "-lgdi32", "-limm32",
    "-lole32", "-lshell32", "-lwinmm", "-lwinspool", "-lcrypt32"
)
& $CC -o $OutExe @AllObjects @LinkLibs
if ($LASTEXITCODE -ne 0) { throw "Linking failed" }

Copy-Item $OutExe $KtyExe -Force
Write-Host "Build succeeded: $OutExe (and $KtyExe)"
