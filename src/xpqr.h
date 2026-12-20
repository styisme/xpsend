/* ============================================================================
 *  XPSend - xpqr.h
 *  QR 码编码器接口（字节模式 / 纠错 L / 版本 1..6 / 8 种掩码自动择优）
 *  纯 C，不依赖 Win32，可在 Linux 上单独编译做单元测试。
 * ==========================================================================*/
#ifndef XPSEND_QR_H
#define XPSEND_QR_H

/* 编码 text（按字节，UTF-8 直接可用）。
 *   modules : 输出缓冲区，至少 41*41 字节，1=黑 0=白，按行存放（stride = size）
 *   cap     : 缓冲区字节数
 *   out_size: 输出边长（21/25/29/33/37/41）
 * 返回 1 成功；0 表示文本太长或参数不对。 */
int qr_encode(const char *text, unsigned char *modules, int cap, int *out_size);

#endif /* XPSEND_QR_H */
