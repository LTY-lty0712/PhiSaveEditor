/* pscloud.h - 云端 summary 重建（上传前重算 RKS / 统计） */
#ifndef PSCLOUD_H
#define PSCLOUD_H

#include "pssave.h"

/* 用存档内容重建 summary，输出 base64 字符串。
 * old_b64 是云端原有的 summary（可为 NULL 或空），用于保留版本号等字段。 */
int ps_build_summary_b64(const char *old_b64, ps_save *s, char *out, int cap);

#endif
