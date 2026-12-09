# LuciaSwap — GTA VI 露西亚模型替换 Mod（LarpCity PC 适配版）

> **仅限单人剧情模式离线使用。本仓库不包含任何游戏本体文件、代码或素材，仅包含开源脚本钩子与插件源码。**

`LuciaSwap` 是一个面向 **GTA VI Xbox Series `v1.0.2.1`（Build `1794606036`）+ [LarpCity](https://github.com/larpcity/larp)** PC 转译层的轻量级中文人物换模插件。支持把主角 **露西亚（Lucia）**（或当前操控角色）实时替换为游戏内任意其他剧情人物（如 **曼迪 `cs_mandy`**）、街头 NPC、制服角色、帮派成员或动物模型，并随时一键安全还原。

## 运行前提与兼容性说明

- **无需额外安装 Mod 框架或运行库**：Release 压缩包已内置静态链接的钩子核心 `ViceHook.dll` 与插件本体，**不需要**额外安装 ScriptHook VI、Kerosene、OpenIV 或 VC++ 运行库。
- **必需环境**：
  1. **PC 转译层**：[LarpCity](https://github.com/larpcity/larp)（推荐 `v1.2.4` 及以上，自带 `mods\` 目录加载器）；
  2. **游戏版本**：GTA VI Xbox Series **`v1.0.2.1`**（PE 时间戳 / Build `1794606036`，`game_scarlett_master.exe`）。其他游戏版本或未来的官方 PC 版因原生函数地址与偏移不同，暂不兼容。
- **版本状态**：当前为 `v1.0.0` 早期测试版（已完成对 Build `1794606036` 全部 6,820 个原生函数的离线自检）。如实机游玩遇到任何问题，欢迎提交 Issue 并附上 `Larp\mods\ViceHook.log`。

---

## 功能特性

- **中文 Direct2D 悬浮菜单（`F4`）**：无需小键盘，菜单打开时自动屏蔽游戏按键，不会误触手机或动作。
- **内置 40+ 精选模型**：包含曼迪（`cs_mandy`）、杰森、剧情女性角色、潮流/海滩/夜店街头女性、女警/空乘/调酒师、帮派女性及鳄鱼等趣味模型。
- **自由指定任意模型**：编辑 [LuciaSwap.ini](LuciaSwap.ini) 即可按 `分类|显示名|模型名(或0x64位哈希)` 添加任意游戏内角色，游戏内按 `Insert` 热重载立即生效。
- **后台自动校验**：进入世界后自动通过 `IS_MODEL_A_PED` 过滤当前版本不存在的模型，避免点到无效条目。
- **一键复制附近路人（`F5`）**：站在任意喜欢的路人旁边，按 `F5` 直接变成对方的模型。
- **安全机制与一键还原（`F6`）**：
  - 露西亚本体不会被删除，而是隐身、无碰撞、冻结、无敌地安全跟随在脚下 25m 处，不破坏主线状态；
  - 驾车状态下替换会自动坐回原驾驶座；
  - 变身角色死亡 2.5 秒后或进入剧情过场时自动切回原版主角；
  - 热重载状态自动持久化（`LuciaSwap.state.ini`），重载插件不丢失原主角引用。
- **LarpCity 专属适配**：
  - 内置针对 Larp 定制的 `ViceHook.dll`，自动识别 `larp-image-*` 映射镜像；
  - `.asi` 插件隔离存放于 `mods\plugins\` 目录，避免 Larp 顶层 `mods\` 加载器按字母顺序误加载或重复加载；
  - 动态扫描重定向后的游戏 TLS 槽位，保证异步生成角色（`spawnPed`）稳定生效。

---

## 快速安装（使用 Release 压缩包）

1. 前往本仓库右侧 **Releases** 下载最新版 `LuciaSwap-v1.0.0-Larp-x64.zip`。
2. 将压缩包内的 `mods` 文件夹**直接解压覆盖到你的 `Larp` 根目录**（与 `options.ini`、`controls.ini` 同级）。
3. 解压后目录结构如下：
   ```text
   Larp\
   ├── bin\larp.exe
   ├── options.ini
   └── mods\
       ├── ViceHook.dll
       └── plugins\
           ├── LuciaSwap.asi
           └── LuciaSwap.ini
   ```
4. 正常启动 Larp 游戏即可。**无需修改任何原版游戏文件**；如需卸载，直接删除 `mods\ViceHook.dll` 和 `mods\plugins\` 即可。

---

## 游戏内按键说明

| 按键 | 功能 |
| :--- | :--- |
| **`F4`** | 打开 / 关闭 中文换模悬浮菜单 |
| **`↑` / `↓`**（或 `W` / `S`） | 菜单内上下移动光标 |
| **`←` / `→`**（或 `A` / `D`） | 切换模型分类 |
| **`Enter`** | 确认替换 / 执行当前选项 |
| **`Backspace` / `Esc`** | 关闭菜单 |
| **`F5`** | 快捷复制身边最近路人 NPC 的模型 |
| **`F6`** | 快捷一键还原露西亚 / 原版主角 |
| **`Insert`** | 热重载插件与 `LuciaSwap.ini` 配置 |
| **`` ` ``（波浪键）** | 打开 / 关闭 ViceHook 调试控制台 |

---

## 自定义指定人物模型（`LuciaSwap.ini`）

用记事本（UTF-8 编码）打开 `Larp\mods\plugins\LuciaSwap.ini`：

```ini
[settings]
# 0 = 随时可替换当前角色；1 = 仅在操控露西亚时允许替换
only_lucia = 0

[models]
# 格式：分类名称|显示名称|模型名(或0x开头的64位MurmurHash3哈希)
剧情角色|曼迪 (Mandy)|cs_mandy
剧情角色|杰森 (Jason)|player_story000_00
自定义|通过哈希指定|0x95460BFDB3907738
```

保存后无需重启游戏，在游戏中按 `Insert`（或在菜单“快捷操作”中点击“重新读取 LuciaSwap.ini 列表”）即可立即生效。

---

## 从源码编译

### 环境要求
- Windows 10 / 11 x64
- **Visual Studio 2022 Build Tools**（勾选“使用 C++ 的桌面开发”工作负载，含 MSVC x64 工具链与 Windows SDK）

### 编译步骤
```bat
:: 1. 编译适配 Larp 的 ViceHook.dll、ViceHook.lib 与离线自检工具 selftest.exe
build-vicehook.cmd

:: 2. 编译 LuciaSwap.asi 插件
build-plugin.cmd

:: 3. （可选）对本地游戏主程序进行离线原生函数自检（不运行游戏代码）
build\selftest.exe "D:\path\to\game_scarlett_master.exe"
```

编译产物位于 `build\` 目录：
- `build\ViceHook.dll` → 复制到 `Larp\mods\`
- `build\LuciaSwap.asi` 和 `LuciaSwap.ini` → 复制到 `Larp\mods\plugins\`

---

## 已知限制与排查

1. **仅支持游戏内已有模型**：由于 GTA VI 的 RPF9 归档与 RAGE 9 骨骼/蒙皮格式目前尚无成熟重打包工具，暂不支持导入外部自制 3D 模型（如 Blender / glTF）。
2. **替换后的 NPC 无法使用主角衣橱/化妆**：GTA VI 的妆容、发型与衣橱系统绑定在主角专属库存树上，替换成 `cs_mandy` 等 NPC 后只能使用其预设外观。
3. **日志排查**：如果进游戏后按 `F4` 无反应或模型加载异常，请查看 `Larp\mods\ViceHook.log`。

---

## 致谢与开源许可

- 本项目插件代码（`src/LuciaSwap.cpp`、`LuciaSwap.ini`）以 **MIT License** 开源。
- 内嵌的钩子核心基于 [ViceHook](https://github.com/0x000NULL/vicehook)（MIT，NativeDB 头文件为 CC BY 4.0）与 [MinHook](https://github.com/TsudaKageyu/minhook)（BSD 2-Clause）。
- 角色切换与 64 位模型处理机制参考了 [Kerosene](https://github.com/ACDevkit/Kerosene)（MIT）与 [ScriptHook VI](https://github.com/modpapi/scripthook-vi) 的公开研究成果。
