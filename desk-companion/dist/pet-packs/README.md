# AIBOX 多套宠物动图包目录（`pet-packs/`）

本目录用于集中存放**多套桌搭宠物动图/表情包**，支持随时切换整套包，或向当前包增量追加新动图：

```text
pet-packs/
├── 01_pudding-cat-gif/   ← 第 1 套：12 组多帧 GIF 动画
├── 02_pudding-cat-art/   ← 第 2 套：12 组 AI 手绘奶白布丁猫插画
├── 03_custom/            ← 预留目录：可直接放别人新生成的动图包
└── (任意新建文件夹)/     ← 新建文件夹放图后，托盘菜单会自动识别！
```

## 怎么切换与追加上传

1. **切换整套动图**：
   - 右键右下角 AIBOX 托盘图标 → **`Pet Packs (切换/追加宠物动图)`** → 直接点选任意文件夹名称（会先清空旧槽位再上传整套新包，并记住当前选中）。
2. **往当前包追加新动作**（比如在 `01_pudding-cat-gif/` 里新增 `coding_4.gif`、`idle_4.gif`）：
   - 把新 `.gif` / `.png` 按规范命名放进当前包文件夹（每状态支持 `1`~`8`）；
   - 右键托盘 → **`Pet Packs`** → 点击 **`Append / Sync Current Pack (追加当前包)`**，**不清空已有动图**，直接增量追加/覆盖上传。
3. **快速新建一套**：
   - 右键托盘 → **`Pet Packs`** → **`Open pet-packs Folder...`** 打开本目录，新建一个子文件夹（如 `04_shiba-gif/`）放入动图即可在托盘菜单中一键选择上传。
4. **命令行 / 脚本接口（可选）**：
   - 查看所有可用包：`curl.exe -s http://127.0.0.1:18080/pet/packs`
   - 切换指定包：`curl.exe -s -X POST "http://127.0.0.1:18080/pet/reload?pack=01_pudding-cat-gif"`
   - 增量追加当前包：`curl.exe -s -X POST "http://127.0.0.1:18080/pet/append"`

> 详细制作规格与 56 槽命名表请见：`desk-companion/docs/PET_PACK_SPEC.md`
