#!/usr/bin/env bash
# =============================================================================
#  XPSend 构建脚本（Linux 主机 + mingw-w64 i686 交叉编译）
#
#  关键点：
#    · -nostdlib / -nostartfiles -nodefaultlibs —— 不链接 msvcrt，
#      入口点为 XPEntry，PE 子系统版本 4.0，Windows 95 可直接加载。
#    · -ffreestanding -fno-builtin —— 所有内存/字符串函数由 src/xpcrt.c 提供。
#    · -fexec-charset=GBK —— 界面中文按 GBK 编码，中文版 Windows 正常显示。
#    · TLS 由第三方 mbedTLS 静态编入（third_party/mbedtls），不使用系统 SChannel，
#      因为 Win95/98 的 SChannel 只到 TLS1.0，撑不起 LocalSend 需要的 TLS1.2。
#    · 只链接 Win95 就存在的系统 DLL：
#      kernel32 user32 gdi32 comctl32 comdlg32 shell32 advapi32 wsock32
# =============================================================================
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CC=${XP_CC:-i686-w64-mingw32-gcc}
WINDRES=${XP_WINDRES:-i686-w64-mingw32-windres}
STRIP=${XP_STRIP:-i686-w64-mingw32-strip}

OUT="$ROOT/build"
OBJ="$OUT/obj"
MBED="$ROOT/third_party/mbedtls"
MBED_OBJ="$OBJ/mbedtls"
mkdir -p "$OBJ" "$MBED_OBJ"

CFLAGS="-m32 -Os -pipe
 -ffreestanding -fno-builtin -fno-stack-protector
 -fno-asynchronous-unwind-tables -fno-ident
 -fno-strict-aliasing -fwrapv
 -finput-charset=UTF-8 -fexec-charset=GBK
 -DWINVER=0x0400 -D_WIN32_WINNT=0x0400 -DWIN32_LEAN_AND_MEAN
 -I$ROOT/src -I$ROOT/third_party/mbedtls/include -I$ROOT/third_party/mbedtls
 -DMBEDTLS_CONFIG_FILE=\"xpsend_config.h\"
 -Wall -Wno-unused-parameter -Wno-unused-function"

SOURCES="xpcrt.c xpjson.c xpnet.c xphttp.c xpxfer.c xpui.c xpmain.c xptls.c xpqr.c xplang.c"

# mbedTLS 里实际用到的模块（其余不编译，减小体积与构建时间）
MBED_SOURCES="aes asn1parse asn1write base64 bignum bignum_core cipher
 cipher_wrap constant_time ctr_drbg ecdh ecdsa ecp ecp_curves entropy
 gcm md oid pem pk pk_wrap pkparse pk_ecc platform platform_util rsa
 rsa_alt_helpers sha1 sha256 ssl_ciphersuites ssl_client ssl_msg ssl_tls
 ssl_tls12_client ssl_tls12_server x509 x509_crt"

echo "[1/4] 编译程序源码"
OBJS=""
for s in $SOURCES; do
    o="$OBJ/${s%.c}.o"
    echo "      $s"
    $CC $CFLAGS -c "$ROOT/src/$s" -o "$o"
    OBJS="$OBJS $o"
done

echo "[2/4] 编译 mbedTLS（TLS 1.2 最小集）"
MBFLAGS="-m32 -Os -pipe -ffunction-sections -fdata-sections
 -fno-stack-protector -fno-asynchronous-unwind-tables -fno-ident
 -ffreestanding
 -DWINVER=0x0400 -D_WIN32_WINNT=0x0400
 -I$MBED/include -I$MBED
 -DMBEDTLS_CONFIG_FILE=\"xpsend_config.h\"
 -Wno-unused-function -Wno-unused-variable"
for s in $MBED_SOURCES; do
    o="$MBED_OBJ/$s.o"
    if [ ! -f "$o" ] || [ "$MBED/library/$s.c" -nt "$o" ] || [ "$MBED/xpsend_config.h" -nt "$o" ]; then
        echo "      $s.c"
        $CC $MBFLAGS -c "$MBED/library/$s.c" -o "$o"
    fi
    OBJS="$OBJS $o"
done

echo "[3/4] 编译资源（图标 + 版本信息）"
$WINDRES -I"$ROOT/src" -I"$ROOT/res" -O coff \
         -i "$ROOT/res/xpsend.rc" -o "$OBJ/xpsend.res.o"
OBJS="$OBJS $OBJ/xpsend.res.o"

echo "[4/4] 链接"
$CC -m32 -o "$OUT/xpsend.exe" $OBJS \
    -nostdlib -nostartfiles -nodefaultlibs \
    -Wl,--subsystem,windows:4.0 -Wl,-e,_XPEntry \
    -Wl,--enable-stdcall-fixup -Wl,--gc-sections \
    -lkernel32 -luser32 -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -ladvapi32 -lwsock32 \
    -lgcc

if [ "${XP_DEBUG:-0}" = "1" ]; then
    echo "      (debug build: 未 strip)"
else
    $STRIP --strip-all "$OUT/xpsend.exe" 2>/dev/null || true
fi

echo
ls -l "$OUT/xpsend.exe"
echo "OK  ->  $OUT/xpsend.exe"
