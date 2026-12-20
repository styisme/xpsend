/* xplang.h —— 界面多语言（中/英） */
#ifndef XPLANG_H
#define XPLANG_H

#define XP_LANG_ZH 0
#define XP_LANG_EN 1

int         lang_get(void);
void        lang_set(int lang);
const char *lang_code(void);
int         lang_parse(const char *s);      /* ini 里的 lang=auto/zh/en */
const char *TR(const char *zh);             /* 中文原文 → 当前语言串 */

/* 拼 "XPSend" + TR(后缀) 的窗口标题；返回轮转的静态缓冲（不分配内存） */
const char *xp_caption(const char *zh);

#endif
