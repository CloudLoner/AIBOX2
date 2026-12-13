AIBOX 豆包包 Q 版 3D 女生 桌搭宠物包（1.0 · 全量 96 套）
============================================================

角色（定稿母版，96 套同一张脸、同一套配色）
------------------------------------------------------------
- 黑色侧分短波波头；精致 3D 脸：细长黑眼、长睫毛、淡粉腮红、浅笑。
- 酒红色厚针织围巾绕颈多圈；黑色翻领小外套 + 黑色小短裤 + 黑色圆头鞋。
- 2 头身 3D 盲盒手办质感，纯白底 #FFFFFF，无文字/字母/数字/边框。

规格
------------------------------------------------------------
- 画布 440×352（5:4），每套 4 帧循环，160ms/帧，loop=0。
- 角色占高 75%~88%，底部留 8~10% 余量。
- 动图平铺在本包根目录（托盘/导入器只扫描包目录下一级文件，不读子文件夹）。

96 槽位分布（7 大状态 ×8 + 10 类语义通知 ×4）
------------------------------------------------------------
主状态：
- coding   00..07  coding_1.gif ~ coding_8.gif
- idle     08..15  idle_1.gif  ~ idle_8.gif
- hot      16..23  hot_1.gif   ~ hot_8.gif
- ai       24..31  ai_1.gif    ~ ai_8.gif
- offwork  32..39  offwork_1.gif~ offwork_8.gif
- happy    40..47  happy_1.gif  ~ happy_8.gif
- dizzy    48..55  dizzy_1.gif  ~ dizzy_8.gif

语义通知：
- call      56..59  call_1.gif      ~ call_4.gif
- confirm   60..63  confirm_1.gif     ~ confirm_4.gif
- success   64..67  success_1.gif   ~ success_4.gif
- alert     68..71  alert_1.gif       ~ alert_4.gif
- water     72..75  water_1.gif      ~ water_4.gif
- rest      76..79  rest_1.gif       ~ rest_4.gif
- delivery  80..83  delivery_1.gif   ~ delivery_4.gif
- message   84..87  message_1.gif    ~ message_4.gif
- build     88..91  build_1.gif      ~ build_4.gif
- celebrate 92..95  celebrate_1.gif ~ celebrate_4.gif

体积提示
------------------------------------------------------------
- 本包 96 套合计约 24.3MB；设备 Flash 紧张（含字库），一次性整套刷入可能超限。
- 建议用托盘「Append / Sync Current Pack」分批追加，每批观察剩余空间后再续传；
  未覆盖的槽位回退到设备内置奶白布丁猫。

导入方法
------------------------------------------------------------
1. 托盘菜单 → Pet Packs → 点选 `07_doubao` 整套切换；
2. 命令行整套重载：
   curl.exe -s -X POST "http://127.0.0.1:18080/pet/reload?pack=07_doubao"
3. 增量追加（不清空旧槽位）：
   curl.exe -s -X POST "http://127.0.0.1:18080/pet/append"

规格详见：desk-companion/docs/PET_PACK_SPEC.md
