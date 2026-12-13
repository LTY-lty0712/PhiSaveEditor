# Phigros 存档格式规格

本文是 `PhiSave` 的底层依据，描述 `game_record.dat`（云存档）的完整二进制结构。
内容由社区开源实现交叉验证得出，并用两套独立实现做过往返校验。

参考来源：

- [PhigrosLibrary](https://github.com/7aGiven/PhigrosLibrary)（C 实现，最早的公开解析）
- [Phi-CloudAction-python](https://github.com/wms26/Phi-CloudAction-python)（Python，含 v5/v6 新字段）
- [Phigrsaves](https://github.com/Bad0RANG3/Phigrsaves)（TypeScript，含字段长度与位掩码说明）
- [PhiStore](https://github.com/html5syt/PhiStore)（C#，含上传协议与 gameKey 语义笔记）

---

## 1. 外层容器

`game_record.dat` 是一个**普通 ZIP**，内含 5 个无扩展名条目：

```
game_record.dat (ZIP)
├── gameKey
├── gameProgress
├── gameRecord
├── settings
└── user
```

每个条目的内容为：

```
+--------+----------------------------------------+
| 1 字节 |        AES-256-CBC 密文（PKCS#7）       |
| 版本号 |                                        |
+--------+----------------------------------------+
```

- 算法：AES-256-CBC，PKCS#7 填充
- 密钥（32 字节）：`6Jaa0qVAJZuXkZCLiOa/Ax5tIZVu+taKUN1V1nqwkks=`（base64）
- IV（16 字节）：`Kk/wisgNYwcAV8WVGMgyUw==`（base64）
- **版本字节不加密**，直接放在密文前面；解密时先跳过它

所有玩家共用同一组密钥，它硬编码在客户端里，因此这不是「加密保护」，只是防止直接肉眼修改。

> 长度关系：密文长度 = 明文向上取整到 16 的倍数。所以 27 字节的明文会产生 32 字节密文，条目总长 33 字节。

---

## 2. 基础数据类型

| 类型 | 编码方式 |
| --- | --- |
| `bool` | 位打包。从字节最低位开始，每 8 个一组；**遇到非 bool 字段立刻结束当前组**（该字节已消耗） |
| `u8` | 无符号 1 字节 |
| `u16` | 小端无符号 2 字节 |
| `i32` | 小端有符号 4 字节 |
| `f32` | 小端 IEEE-754 单精度 4 字节 |
| `varshort` | 变长整数。首字节最高位为续位：`(b0 & 0x7F) \| (b1 << 7)`，1~2 字节，最大 32767 |
| `string` | `varshort` 字节长度 + UTF-8 字节串（长度按 **UTF-8 字节**计，不是字符数） |
| `nibble` | 一个字节拆成低 4 位 / 高 4 位两个字段 |

位打包的坑：`gameProgress` 开头连续 4 个 bool 占 1 字节，紧跟的 `completed` 字符串从下一字节开始。
如果只写 3 个 bool 就接其他字段，剩下的 5 个高位补 0，仍然占满 1 字节。

---

## 3. gameProgress（主线进度）

版本 1~6，字段随版本递增。**只追加，不修改**，所以高版本文件用低版本结构解析时，多出来的字节会留在末尾。

### 所有版本共有

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `isFirstRun` | bool | 是否首次运行 |
| `legacyChapterFinished` | bool | 旧章节是否完成 |
| `alreadyShowCollectionTip` | bool | 收藏品提示是否已展示 |
| `alreadyShowAutoUnlockINTip` | bool | 自动解锁 IN 提示是否已展示 |
| `completed` | string | 剧情完成串，用于解锁全部曲目与课题模式入口 |
| `songUpdateInfo` | u8 | 曲目表更新标记 |
| `challengeModeRank` | u16 | 课题分 = 等级 × 100 + 定数和 |
| `money` | 5 × varshort | Data 货币，依次为 KB / MB / GB / TB / PB |
| `unlockFlagOfSpasmodic` | u8 位掩码 | Spasmodic 解锁位（4 位） |
| `unlockFlagOfIgallta` | u8 位掩码 | Igallta 解锁位（4 位） |
| `unlockFlagOfRrharil` | u8 位掩码 | Rrhar'il 解锁位（4 位） |
| `flagOfSongRecordKey` | u8 位掩码 | IN 达到 S 后解锁 AT 的曲目（8 位） |

`flagOfSongRecordKey` 的位序（社区资料）：

| bit | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 曲目 | 倒霉蛋 | 船 | Shadow | 心之所向 | inferior | DESTRUCTION 3,2,1 | Distorted Fate | Cuvism |

### v2 追加（≥ 2.5.1）

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `randomVersionUnlocked` | u8 位掩码 | 单曲 Random 的 6 个切片（6 位） |

### v3 追加（≥ 3.0.0，第八章）

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `chapter8UnlockBegin` | bool | 第八章入场 |
| `chapter8UnlockSecondPhase` | bool | 第八章第二阶段 |
| `chapter8Passed` | bool | 第八章通关 |
| `chapter8SongUnlocked` | u8 位掩码 | 第八章 6 首曲目（6 位） |

`chapter8SongUnlocked` 位序：

| bit | 0 | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- | --- |
| 曲目 | Crave Wave | The Chariot ~REVIIVAL~ | Retribution | Luminescence | Distorted Fate | DESTRUCTION 3,2,1 |

### v4 追加（≥ 3.8.1）

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `flagOfSongRecordKeyTakumi` | u8 位掩码 | 第四章 Takumi 包 AT 解锁位（3 位） |

### v5 追加（4.0.0，第九章表层）

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `chapter9UnlockBegin` | bool | 第九章入场 |
| `chapter9SecretChallengePendingLifeUnlock` | bool | 新生命档位提示未确认 |
| `chapter9SongUnlocked` | u8 位掩码 | 第九章表层 6 首曲目 |
| `chapter9SecretChallengeLifeTier` | 低 4 位 | 已解锁生命档位上限 |
| `chapter9SecretChallengeSelectedLifeTier` | 高 4 位 | 当前选用档位 |
| `chapter9SecretPassword` | string | 隐藏曲密码，未通过时为 `"0"` |

生命档位对照：

| 档位 | 0 | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- | --- |
| 生命值 | 1 | 10 | 50 | 100 | 200 |

`chapter9SongUnlocked` 位序：

| bit | 0 | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- | --- |
| 曲目 | Implexrough | About The Universe | Evanescent | Exoplanetary Mirage | Entrance to the Chaos | True Home, True World |

### v6 追加（4.0.1，第九章里层）

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `chapter9Phase2SongUnlocked` | u8 位掩码 | 里层 6 首曲目 |
| `chapter9Phase2Begin` | bool | 里层入场 |
| `chapter9Phase2Passed` | bool | 里层通关 |
| `c9BaselineChallengeReached` | bool | 已开启最终基准挑战 |
| `chapter9Phase2Step` | u8 | 剧情阶段 0~4 |

`chapter9Phase2SongUnlocked` 位序：

| bit | 0 | 1 | 2 | 3 | 4 | 5 |
| --- | --- | --- | --- | --- | --- | --- |
| 曲目 | Ametrine | Petrichor | ハテ | Desultory Signals | Message | What do you want more than a Happy ending? |

`chapter9Phase2Step` 语义：

| step | 含义 |
| --- | --- |
| 0 | 第二部分入场 |
| 1 | 等待完成 True Home, True World (Rework) |
| 2 | Ametrine 已解锁 |
| 3 | Petrichor 已解锁 |
| 4 | 已到达最终挑战（通关后仍为 4） |

> 注意：stage 与曲目位是两套独立数据。游戏按 `step` 推进剧情，按位掩码解锁曲目，二者不一致时可能出现「剧情到了但曲子没解锁」。

---

## 3.5 章节解锁：存档里没有这个字段

这是最容易误解的一点。`gameProgress` 里**没有** `chapter5Unlocked` 之类的布尔值，前七章的开放状态完全由 `gameRecord` 里的成绩实时计算：

| 章节 | 游戏内判定条件 | 存档里的对应操作 |
| --- | --- | --- |
| Chapter Legacy（原 1~4 章） | 默认开放 | 无 |
| Chapter 5 霓虹灯牌 | Legacy 任意难度累计 6 个 A | 给 Legacy 6 首曲目写入 ≥ 880000；`legacyChapterFinished = true` |
| Chapter 6 方舟蜃景 | Leave All Behind 任意难度 A | 写入 L.A.B. 成绩；前置还需 `unlockFlagOfSpasmodic = 0b1111` 与 Spasmodic A |
| Chapter 7 时钟链接 | Igallta 任意难度 A | 写入 Igallta 成绩；`unlockFlagOfIgallta = 0b1111` |
| Chapter 8 凌日潮汐 | Rrhar'il 任意难度 A | 写入 Rrhar'il 成绩；`unlockFlagOfRrharil = 0b1111` |
| Chapter 9 穹顶孤舟 | Distorted Fate 任意难度 A | 写入 Distorted Fate 成绩；`chapter9UnlockBegin = true` |
| Side Story 1 忘忧宫 | 随主线（第五章后） | 无 |
| Side Story 2 弭刻日 | Rrhar'il A，与第八章同时开放 | 同第八章 |
| Side Story 3 盗乐行 | NO ONE YES MAN 任意难度 A | 写入该曲成绩 |
| Side Story 4 无相乡 | 阅读收集品《档案·无相乡调查报告》 | 收集品记录，无法由成绩推导 |

因此工具里的「解锁章节」本质上是**写成绩**：只在该曲目没有任何 A 级记录时补一条 890000 / 89.0%，已有更高成绩则不动。第八章、第九章另外有显式的状态位和曲目位掩码，会一并设置。

## 4. gameRecord（全曲成绩）

版本固定为 1。

```
varshort  曲目数量
重复 N 次：
    string  曲目 ID（通常带 ".0" 后缀）
    u8      本条负载长度 L
    u8      难度解锁掩码（bit0 EZ / 1 HD / 2 IN / 3 AT / 4 Legacy）
    u8      FC 掩码（同上位序）
    对掩码中每个置位的难度，依次写：
        i32  分数（0 ~ 1000000）
        f32  ACC（0 ~ 100，不是 0~1）
```

`L = 2 + 8 × 置位数量`，最大 42。解析时必须按 `L` 跳到下一条，不能只靠掩码推断——否则遇到脏数据会整段错位。

ACC 与分数的关系：分数来自连击与判定，ACC 只由判定决定，两者不严格对应，因此都要单独写。

---

## 5. gameKey（收藏品 / 单曲 / 曲绘 / 头像）

版本 1~3。结构是一张「Key → 状态」的表：

```
varshort  条目数
重复 N 次：
    string  名称（曲目 ID 或收藏品 ID）
    u8      负载长度 L
    u8      类型掩码（低 5 位有效）
    u8 × (L - 1)   flag 数值
```

类型掩码的 5 位含义：

| bit | 0 | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- | --- |
| 含义 | 收藏品碎片已读 | 单曲解锁 | 收藏品获得 | 曲绘 | 头像 |

规则：

- `L = 1 + popcount(类型掩码)`，即 flag 数值的个数等于置位数
- flag 数值按「置位从低到高」的顺序存放，与位一一对应
- 例：`type = 0b00111` → `L = 4`，后面跟 3 个 flag
- 例：`type = 0b00000` → `L = 1`，没有 flag

尾部字段：

| 版本 | 字段 |
| --- | --- |
| v1 | `lanotaReadKeys`（u8 位掩码） |
| v2 追加 | `camelliaReadKey`（u8 位掩码） |
| v3 追加 | `sideStory4BeginReadKey`（u8）、`oldScoreClearedV390`（u8） |

---

## 6. settings（游戏设置）

版本 1。

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `chordSupport` | bool | 多押辅助 |
| `fcAPIndicator` | bool | FC / AP 指示器 |
| `enableHitSound` | bool | 打击音效 |
| `lowResolutionMode` | bool | 低分辨率 |
| `deviceName` | string | 设备名 |
| `bright` | f32 | 背景亮度 |
| `musicVolume` | f32 | 音乐音量 |
| `effectVolume` | f32 | 界面音效 |
| `hitSoundVolume` | f32 | 打击音效音量 |
| `soundOffset` | f32 | 谱面延迟（秒） |
| `noteScale` | f32 | 按键缩放 |

4 个 bool 共占 1 字节，之后才是字符串。

---

## 7. user（玩家资料）

版本 1。

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `showPlayerId` | bool | 右上角显示 ID |
| `selfIntro` | string | 自我介绍 |
| `avatar` | string | 头像资源名 |
| `background` | string | 背景资源名 |

---

## 8. 存档之外：summary

云端 `_GameSave` 记录里还有一个 `summary` 字段，是 **base64 编码的另一段二进制**，不在 `game_record.dat` 里：

```
u8       saveVersion（常见 81）
u16      challenge
f32      rks
varshort gameVersion
string   avatar
u16 × 3  EZ 的 (通关数, FC 数, Φ 数)
u16 × 3  HD
u16 × 3  IN
u16 × 3  AT
```

它只影响云端列表展示（RKS、课题分、通关统计），但上传后应当一起更新，否则云存档列表会显示旧数据。

RKS 计算：

```
单曲 RKS = 定数 × ((ACC × 100 - 55) / 45)²      （ACC ≥ 70，否则记 0）
总 RKS   = (Φ 最高单曲 RKS + Best19 之和) / 20
```

---

## 9. 为什么这样改不会写坏

1. **长度可重算**：所有变长结构（字符串、成绩负载、Key 负载）都有自己的长度前缀，重建时按实际字节数重新计算，不依赖原值。
2. **位掩码与数据同源**：`unlock` 掩码由 `levels` 的键重新推导，不会出现「掩码说解锁但没数据」。
3. **未知数据保留**：任何结构解析后若还有剩余字节，会以 `_extra` 原样保存并在写回时追加；未知的 ZIP 条目也原样保留。
4. **版本号不猜**：写回时沿用解析到的版本字节；若版本高于本工具已知版本，用最高已知结构解析，剩余字节进 `_extra`，不会降级覆盖。
5. **失败即中止**：条目无法解析时整条原样回写（`_raw`），界面会明确提示该条目不可编辑。

工具的 `phisave/selftest.py` 会用 v1~v6 的合成数据做「解析 → 重建 → 逐字节比对」，并用第三方实现交叉校验过字段语义。
