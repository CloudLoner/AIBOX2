# AIBOX 工位桌搭伴侣（Desk Companion）

基于 **USB 串口直连 + PC 原生绿色伴侣（不连 Wi-Fi）** 的工位桌面伴侣方案，支持重力感应横竖屏自动旋转与 3 套 Apple 浅色渐变玻璃主题。

## 目录结构

```text
desk-companion/
├── README.md        # 本说明
├── dist/            # 【绿色便携包】直接拷去公司 PC 双击运行（aibox-agent.exe + config.ini）
├── pc-agent/        # C++20 Win32 原生托盘伴侣源码（MinGW 静态单文件，内存 ~3MB，CPU 0%）
├── docs/            # 工程文档
│   ├── DESIGN.md    # 系统架构、硬件 I2C 实测表、串口协议与主题设计规范
│   ├── PLAN.md      # 分阶段开发计划与当前实现进度
│   └── HANDOFF.md   # 交付产物、常用命令、避坑清单与接手说明
└── assets/          # 视觉素材
    ├── mockups/     # 3 套主题设计效果图
    └── screenshots/ # 3 套主题真机串口实抓截图
```

> 设备端固件代码已规范集成于仓库 `firmware/base/`（`components/desk_link/`、`components/board/board_imu.c`、`components/ui/`）。
