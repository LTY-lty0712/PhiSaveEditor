/* t_json.c - JSON 解析回归测试（重点覆盖数组） */
#include <stdio.h>
#include <string.h>
#include "psjson.h"

static int fails = 0;

static void check(const char *label, const char *got, const char *want)
{
    int ok = (strcmp(got, want) == 0);
    if (!ok) fails++;
    printf("  %-22s %s\n", label, ok ? "OK" : "FAIL");
    if (!ok) printf("      got=[%s] want=[%s]\n", got, want);
}

int main(void)
{
    char buf[2048];

    /* 1) 普通嵌套对象 */
    const char *a = "{\"data\":{\"error\":\"authorization_pending\"},\"success\":false}";
    ps_json_get(a, "error", buf, sizeof(buf));
    check("nested object", buf, "authorization_pending");

    /* 2) 数组里的对象（这就是线上翻车的结构） */
    const char *b =
        "{\"results\":[{\"createdAt\":\"2022-09-17T04:13:21.024Z\","
        "\"gameFile\":{\"__type\":\"File\",\"name\":\".save\","
        "\"url\":\"https://rak3ffdi.tds1.tapfiles.cn/gamesaves/x/.save\"},"
        "\"objectId\":\"6325496117a84d5030a64ca9\"}]}";
    ps_json_get(b, "url", buf, sizeof(buf));
    check("url in array", buf, "https://rak3ffdi.tds1.tapfiles.cn/gamesaves/x/.save");

    ps_json_get(b, "objectId", buf, sizeof(buf));
    check("objectId in array", buf, "6325496117a84d5030a64ca9");

    /* 3) 数组里取不到时继续往后走 */
    const char *c =
        "{\"list\":[{\"k\":1},{\"k\":2}],\"tail\":{\"want\":\"hit\"}}";
    ps_json_get(c, "want", buf, sizeof(buf));
    check("skip array then hit", buf, "hit");

    /* 4) raw 提取嵌套对象 */
    const char *d = "{\"data\":{\"kid\":\"K\",\"scope\":\"public_profile\"},\"now\":1}";
    ps_json_raw(d, "data", buf, sizeof(buf));
    check("raw object", buf, "{\"kid\":\"K\",\"scope\":\"public_profile\"}");

    /* 5) 真实 summary 里的 base64（含 + / =） */
    const char *e =
        "{\"summary\":\"B1oBWqtVQaIBDeOCguOBuuOCguOBujEBAAEAAAA/ABEAAACQABcAAQAMAAAAAAA=\","
        "\"name\":\"save\"}";
    ps_json_get(e, "summary", buf, sizeof(buf));
    check("base64 value", buf,
          "B1oBWqtVQaIBDeOCguOBuuOCguOBujEBAAEAAAA/ABEAAACQABcAAQAMAAAAAAA=");

    /* 6) direct：必须取外层 objectId，而不是 gameFile 里的 */
    const char *f =
        "{\"results\":[{\"gameFile\":{\"__type\":\"File\",\"objectId\":\"FILEID\","
        "\"url\":\"https://x/y\"},\"objectId\":\"SAVEID\",\"summary\":\"SUM\"}]}";
    ps_json_get_direct(f, "objectId", buf, sizeof(buf));
    check("direct outer objectId", buf, "SAVEID");
    ps_json_get_direct(f, "summary", buf, sizeof(buf));
    check("direct summary", buf, "SUM");

    /* 递归搜索仍会拿到 gameFile 内的 objectId（证明 direct 的必要性） */
    ps_json_get(f, "objectId", buf, sizeof(buf));
    check("recursive hits inner", buf, "FILEID");

    printf("\n%s\n", fails ? "存在失败" : "全部通过");
    return fails ? 1 : 0;
}
