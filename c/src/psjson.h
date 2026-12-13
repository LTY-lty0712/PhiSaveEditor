/* psjson.h - 极简 JSON 取值（够解析 TapTap / LeanCloud 响应即可） */
#ifndef PSJSON_H
#define PSJSON_H

/* 在 json 中递归查找第一个名为 key 的成员：
 *   - 值是字符串 → 写入 out（自动反转义）
 *   - 值是数字 / true / false / null → 原文写入 out
 * 成功返回 0，找不到返回 -1。
 */
int ps_json_get(const char *json, const char *key, char *out, int outcap);

/* 在上述基础上，只在指定的父对象内查找。parent_key 为 NULL 时等价于全文件搜索。 */
int ps_json_get_in(const char *json, const char *parent_key,
                   const char *key, char *out, int outcap);

/* 取 key 对应值的「原始 JSON 文本」（对象/数组原样，字符串带引号） */
int ps_json_raw(const char *json, const char *key, char *out, int outcap);

/* 只在 results[0] 这个对象的「第一层」查找，不进入嵌套对象。
   用于区分 gameFile.objectId 与外层 objectId 这种同名不同层的字段。 */
int ps_json_get_direct(const char *json, const char *key, char *out, int outcap);

#endif
