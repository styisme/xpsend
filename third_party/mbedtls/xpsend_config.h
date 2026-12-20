/* ===========================================================================
 *  xpsend_config.h  ——  mbedTLS 的最小配置（只保留 TLS 1.2 + RESTful 传输）
 *
 *  取舍原则：
 *    1. 只要 TLS 1.2（TLS 1.3 的握手实现体积大，且对端 LocalSend 走 1.2 即可）；
 *    2. 只开 ECDHE-RSA 与 RSA 两种密钥交换，覆盖 Flutter/BoringSSL 与老浏览器；
 *    3. 只开 AES-GCM（现代对端都支持），省掉 CBC 与 ChaCha20 的代码；
 *    4. 不做证书链校验（authmode=NONE），因为 LocalSend 生态本来就用自签名证书，
 *       但保留 X.509 解析能力以读取自己/对端的证书。
 * ===========================================================================*/
#ifndef XPSEND_MBEDTLS_CONFIG_H
#define XPSEND_MBEDTLS_CONFIG_H

/* ---------------------------------------------------------------- 平台 --- */
#include <stddef.h>
#include <stdarg.h>
/* 用自身的格式化实现，避免 _WIN32 分支去引用 vsnprintf_s */
int xp_tls_snprintf(char *buf, size_t n, const char *fmt, ...);
#define MBEDTLS_PLATFORM_STD_SNPRINTF xp_tls_snprintf

#define MBEDTLS_HAVE_TIME
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY          /* 用我们自己的 HeapAlloc 包装 */
#define MBEDTLS_PLATFORM_TIME_ALT
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT

/* ---------------------------------------------------------------- 协议 --- */
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_PROTO_TLS1_2
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_SRV_C
#define MBEDTLS_SSL_CONTEXT_SERIALIZATION   /* 不启用，仅防误用；实际未开启 */
#undef  MBEDTLS_SSL_CONTEXT_SERIALIZATION

/* 密钥交换 */
#define MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED
#define MBEDTLS_KEY_EXCHANGE_RSA_ENABLED

/* ------------------------------------------------------------ 密码算法 --- */
#define MBEDTLS_AES_C
#define MBEDTLS_GCM_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA1_C
#define MBEDTLS_MD_C
#define MBEDTLS_CIPHER_C

/* 非对称 */
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_RSA_C
#define MBEDTLS_PKCS1_V15
#define MBEDTLS_PKCS1_V21
#define MBEDTLS_ECDH_C
#define MBEDTLS_ECP_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_NIST_OPTIM

/* 编码 / 证书 */
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_OID_C
#define MBEDTLS_PK_C
#define MBEDTLS_PK_PARSE_C
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C
#define MBEDTLS_PEM_PARSE_C
#define MBEDTLS_BASE64_C

/* 随机数 */
#define MBEDTLS_CTR_DRBG_C
#define MBEDTLS_ENTROPY_C

/* ---------------------------------------------------------------- 关闭 --- */
/* 明确关掉不需要、且会显著增大体积或引入 stdio/文件系统的模块 */
/* 不要定义 MBEDTLS_NO_DEFAULT_ENTROPY_SOURCES，否则硬件熵源也被关掉 */

/* 说明：以下模块默认就不开，这里写出来是为了防止误加 */
/* #define MBEDTLS_NET_C */
/* #define MBEDTLS_TIMING_C */
/* #define MBEDTLS_FS_IO */
/* #define MBEDTLS_SSL_PROTO_TLS1   */
/* #define MBEDTLS_SSL_PROTO_TLS1_1 */
/* #define MBEDTLS_SSL_PROTO_TLS1_3 */
/* #define MBEDTLS_CERTS_C */
/* #define MBEDTLS_DEBUG_C */

#endif /* XPSEND_MBEDTLS_CONFIG_H */
