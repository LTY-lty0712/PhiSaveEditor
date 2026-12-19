/* t_cloud_create.c - 云存档「无记录时新建 / 有记录时更新」自检
 *
 * 不连真实云端：配合把 pstaptap.c 里的 LC 地址指向本地 mock 服务的测试构建使用
 * （见 c/README.md 的说明）。测的是 ps_cloud_upload 的两条分支：
 *   - meta->save_object_id 为空 → POST /1.1/classes/_GameSave，回填新 objectId
 *   - 有 save_object_id        → PUT /1.1/classes/_GameSave/<id>，不回填
 * 以及失败路径：POST 返回 500、201 但没有 objectId。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pstaptap.h"

int main(void)
{
    static unsigned char blob[2048];
    for (int i = 0; i < (int)sizeof(blob); i++) blob[i] = (unsigned char)(i * 7 + 3);

    int fail = 0;
    char err[512], url[1024], newid[64];
    ps_cloud_meta m;
    int rc;

    /* 1) 云端无记录 → 新建 */
    memset(&m, 0, sizeof(m));
    strcpy(m.user_object_id, "user123");
    err[0] = 0; url[0] = 0; newid[0] = 0;
    rc = ps_cloud_upload("sess", 0, &m, blob, sizeof(blob), "c3Vt",
                         err, sizeof(err), url, sizeof(url), newid, sizeof(newid));
    printf("1 create      rc=%d newid=%s url=%s err=%s\n", rc, newid, url, err);
    if (rc != 0 || strcmp(newid, "newSaveObj1") != 0 || !url[0]) fail++;

    /* 2) 云端已有记录 → 更新（不产生新 id） */
    memset(&m, 0, sizeof(m));
    strcpy(m.user_object_id, "user123");
    strcpy(m.save_object_id, "oldSaveObj");
    strcpy(m.summary_b64, "b2xk");
    err[0] = 0; url[0] = 0; newid[0] = 0;
    rc = ps_cloud_upload("sess", 0, &m, blob, sizeof(blob), NULL,
                         err, sizeof(err), url, sizeof(url), newid, sizeof(newid));
    printf("2 update      rc=%d newid=%s err=%s\n", rc, newid, err);
    if (rc != 0 || newid[0]) fail++;

    /* 3) 连账号 id 都没有 → 直接拒绝 */
    memset(&m, 0, sizeof(m));
    err[0] = 0;
    rc = ps_cloud_upload("sess", 0, &m, blob, sizeof(blob), NULL,
                         err, sizeof(err), url, sizeof(url), newid, sizeof(newid));
    printf("3 no user     rc=%d err=%s\n", rc, err);
    if (rc == 0 || !err[0]) fail++;

    /* 4) 新建时服务端返回 500 → 报错且不给新 id */
    memset(&m, 0, sizeof(m));
    strcpy(m.user_object_id, "user_fail");
    err[0] = 0; newid[0] = 0;
    rc = ps_cloud_upload("sess", 0, &m, blob, sizeof(blob), "c3Vt",
                         err, sizeof(err), url, sizeof(url), newid, sizeof(newid));
    printf("4 create 500  rc=%d newid=%s err=%s\n", rc, newid, err);
    if (rc == 0 || strstr(err, "新建云存档记录失败") == NULL || newid[0]) fail++;

    /* 5) 新建时 201 但响应里没有 objectId → 不能当成功 */
    memset(&m, 0, sizeof(m));
    strcpy(m.user_object_id, "user_noid");
    err[0] = 0; newid[0] = 0;
    rc = ps_cloud_upload("sess", 0, &m, blob, sizeof(blob), "c3Vt",
                         err, sizeof(err), url, sizeof(url), newid, sizeof(newid));
    printf("5 create noid rc=%d newid=%s err=%s\n", rc, newid, err);
    if (rc == 0 || strstr(err, "objectId") == NULL || newid[0]) fail++;

    /* 6) 登录后查询：账号没有 _GameSave → 返回 1（不是失败），user id 已填、save id 为空 */
    {
        unsigned char *data = NULL;
        size_t len = 0;
        char nick[64] = "";
        memset(&m, 0, sizeof(m));
        err[0] = 0;
        rc = ps_cloud_download("sess", 0, &data, &len, &m, nick, sizeof(nick), err, sizeof(err));
        printf("6 download empty rc=%d user=%s save='%s' nick=%s err=%s\n",
               rc, m.user_object_id, m.save_object_id, nick, err);
        if (rc != 1 || strcmp(m.user_object_id, "user123") != 0 || m.save_object_id[0] ||
            strcmp(nick, "MockTester") != 0 || data != NULL)
            fail++;
        free(data);
    }

    printf("cloud_create: %s\n", fail ? "FAIL" : "ALL PASS");
    return fail ? 1 : 0;
}
