#!/usr/bin/env bash
# Build ZoneFull with the MSVC toolchain found on this machine.
# Override the detection with MSVC_DIR / SDK_DIR / SDK_VER if needed.
set -e

ROOT="$(cd "$(dirname "$0")" && pwd -W)"

# /c/foo -> C:/foo (MSVC tools do not understand MSYS paths)
win_path() { printf '%s' "$1" | sed -E 's#^/([a-zA-Z])/#\1:/#'; }
OUT="$ROOT/build"
mkdir -p "$OUT/obj"

# ---------- locate MSVC ----------
if [ -z "$MSVC_DIR" ]; then
  VSWHERE="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
  if [ -x "$VSWHERE" ]; then
    VS_INSTALL="$("$VSWHERE" -latest -products '*' \
      -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
      -property installationPath | tr -d '\r')"
    VS_INSTALL="$(printf '%s' "$VS_INSTALL" | tr '\\' '/')"
    if [ -n "$VS_INSTALL" ] && [ -d "$VS_INSTALL/VC/Tools/MSVC" ]; then
      LATEST="$(ls "$VS_INSTALL/VC/Tools/MSVC" | sort -V | tail -1)"
      MSVC_DIR="$VS_INSTALL/VC/Tools/MSVC/$LATEST"
    fi
  fi
fi
if [ -z "$MSVC_DIR" ] || [ ! -d "$MSVC_DIR" ]; then
  echo "[ERROR] MSVC not found. Install the 'Desktop development with C++' workload, or set MSVC_DIR." >&2
  exit 1
fi

# ---------- locate Windows SDK ----------
if [ -z "$SDK_DIR" ]; then
  for base in "/c/Program Files (x86)/Windows Kits/10" "/c/Program Files/Windows Kits/10"; do
    if [ -d "$base/Include" ]; then
      SDK_DIR="$(win_path "$base")"
      break
    fi
  done
fi
if [ -z "$SDK_DIR" ] || [ ! -d "$SDK_DIR/Include" ]; then
  echo "[ERROR] Windows 10/11 SDK not found. Set SDK_DIR." >&2
  exit 1
fi
if [ -z "$SDK_VER" ]; then
  SDK_VER="$(ls "$SDK_DIR/Include" | grep -E '^10\.' | sort -V | tail -1)"
fi
if [ -z "$SDK_VER" ]; then
  echo "[ERROR] no Windows 10/11 SDK version found under $SDK_DIR/Include" >&2
  exit 1
fi

CL="$MSVC_DIR/bin/Hostx64/x64/cl.exe"
LINK="$MSVC_DIR/bin/Hostx64/x64/link.exe"
RC="$SDK_DIR/bin/$SDK_VER/x64/rc.exe"

export INCLUDE="$MSVC_DIR/include;$SDK_DIR/Include/$SDK_VER/ucrt;$SDK_DIR/Include/$SDK_VER/um;$SDK_DIR/Include/$SDK_VER/shared;$SDK_DIR/Include/$SDK_VER/winrt"
export LIB="$MSVC_DIR/lib/x64;$SDK_DIR/Lib/$SDK_VER/ucrt/x64;$SDK_DIR/Lib/$SDK_VER/um/x64"

echo "[..] MSVC  $MSVC_DIR"
echo "[..] SDK   $SDK_VER"

# ---------- compile ----------
OBJS=""
for f in common model engine overlay ui main; do
  "$CL" -nologo -c -std:c++17 -EHsc -O2 -MT -utf-8 -DUNICODE -D_UNICODE -W3 \
    "-Fo:$OUT/obj/$f.obj" "$ROOT/src/$f.cpp"
  OBJS="$OBJS $OUT/obj/$f.obj"
done

# ---------- file icon ----------
# The repo ships no .ico: the icon is rendered by the app itself (same GDI+ code
# that draws the in-window logo), so the two can never drift apart.
if [ ! -f "$ROOT/src/app.ico" ]; then
  echo "[..] src/app.ico missing, generating it with a bootstrap build"
  "$LINK" -nologo -SUBSYSTEM:WINDOWS -OUT:"$OUT/bootstrap.exe" $OBJS \
    user32.lib gdi32.lib gdiplus.lib dwmapi.lib shell32.lib comdlg32.lib advapi32.lib ole32.lib
  "$OUT/bootstrap.exe" --dump-icons "$(win_path "$ROOT")/src/app.ico"
  rm -f "$OUT/bootstrap.exe"
fi

# ---------- resources: icon + version info ----------
"$RC" -nologo -fo "$OUT/app.res" "$ROOT/src/app.rc"

# ---------- link ----------
"$LINK" -nologo -SUBSYSTEM:WINDOWS -OUT:"$OUT/ZoneFull.exe" $OBJS "$OUT/app.res" \
  user32.lib gdi32.lib gdiplus.lib dwmapi.lib shell32.lib comdlg32.lib advapi32.lib ole32.lib

echo "[OK] $OUT/ZoneFull.exe"
