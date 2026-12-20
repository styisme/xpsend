#!/bin/bash
# =============================================================================
#  make-cert.sh —— 生成内嵌的自签名证书（DER 形式写入 src/xpsend_cert.h）
#
#  说明：证书与私钥被打包进 EXE，作为"开箱即用"的默认身份。
#        它是公开的，只用于把链路加密，不能当作"证明我是谁"的凭据。
#        想要每台机器独立身份的用户，可以自己生成一份放到 EXE 目录：
#            xpsend.crt  （PEM 或 DER 的 X.509 证书）
#            xpsend.key  （PEM 或 DER 的 PKCS#8 私钥）
#        程序启动时若发现这两个文件就优先使用它们。
# =============================================================================
set -e
cd "$(dirname "$0")/.."

CN="${1:-XPSend}"
OUT=src/xpsend_cert.h
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

if ! command -v openssl >/dev/null 2>&1; then
    echo "需要 openssl 来生成证书" >&2
    exit 1
fi

openssl req -x509 -newkey rsa:2048 -keyout "$TMP/k.pem" -out "$TMP/c.pem" \
    -days 7300 -nodes -subj "/CN=$CN/O=XPSend" \
    -addext "keyUsage=digitalSignature,keyEncipherment" \
    -addext "extendedKeyUsage=serverAuth" 2>/dev/null

openssl x509 -in "$TMP/c.pem" -outform DER -out "$TMP/c.der"
openssl pkcs8 -topk8 -nocrypt -in "$TMP/k.pem" -outform DER -out "$TMP/k.der"

python3 - "$TMP/c.der" "$TMP/k.der" "$OUT" <<'PY'
import sys
cert, key, out = sys.argv[1], sys.argv[2], sys.argv[3]
def arr(path, name, note):
    d = open(path, 'rb').read()
    body = ",".join(str(b) for b in d)
    return ("/* %s，%d 字节 */\nstatic const unsigned char %s[] = {%s};\n"
            % (note, len(d), name, body))
head = ("/* ===========================================================================\n"
        " *  xpsend_cert.h  ——  由 tools/make-cert.sh 生成，请勿手工编辑\n"
        " *  内嵌的自签名证书与私钥：让 TLS 开箱即用。公开材料，只用于加密链路。\n"
        " * ==========================================================================*/\n"
        "#ifndef XP_CERT_H\n#define XP_CERT_H\n\n")
open(out, 'w').write(head
    + arr(cert, 'xp_cert_der', 'X.509 证书 DER')
    + "\n" + arr(key, 'xp_key_der', 'PKCS#8 私钥 DER')
    + "\n#endif /* XP_CERT_H */\n")
print("wrote", out)
PY

echo "证书指纹:"; openssl x509 -in "$TMP/c.pem" -noout -fingerprint -sha256 | cut -d= -f2
ls -l "$OUT"
