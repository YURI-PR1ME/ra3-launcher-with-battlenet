# RA3 1.12 和日冕 3.259 双模式启动器

## 日常使用

从 CrossOver 的 MAIN 容器打开原来的 RA3 快捷方式。直接运行 RA3.exe 会打开选择界面。先选原版或日冕，再单独决定是否勾选「启用战网」，最后按启动按钮。切换游戏模式时，复选框保留当前状态。启动器会记住上次启动时的选择和日冕资源路径。

| 游戏模式 | 不勾选「启用战网」 | 勾选「启用战网」 |
| --- | --- | --- |
| 原版 1.12 | 原版单机 | 原有 winmm 战网模式 |
| 日冕 3.259 | 日冕单机，直接加载日冕插件 | 日冕和战网同时加载，使用日冕大厅 |

日冕首次使用时点「选择日冕资源…」，在完整日冕安装中选 `CoronaData/Corona/corona_3.259.lyi`。不要选音乐包。文件夹中若有 `coronaBGM_3.228.lyi`，启动器会一并加载。这里不需要运行日冕客户端，也不需要运行 .command。

本机已选好 BOOTCAMP 上的资源，启动前保持该分区挂载。如果要脱离 BOOTCAMP，请将完整的日冕安装目录放在本机，再重新选择主资源。单独复制一个 .lyi 文件不够。单机使用日冕的 bin 和 tools，联机使用战网 2.0 的 ThirdParty。两种方式都需要完整安装的 OnlineData.json，启动器会依次查找 CoronaData 和 Data 目录。启动器不会更新日冕资源，版本更新仍需通过日冕客户端完成。

日冕联机沿用原来的战网路径，换目录后可浏览选择 `RA3BattleNetData/Contents/NativeDll.dll`。原版专用的 FPU 和诊断选项只在原版启用战网时可用。日冕默认使用 1600 × 900 窗口，可以在命令行输入框中填 `-win -xres 1024 -yres 768` 或 `-fullscreen`。

## 本机安装与还原

本机已安装。游戏目录的 RA3.exe 是唯一需要打开的程序。与游戏目录并列的 RA3-Corona 文件夹保存日冕辅助组件、设置和日志。请保留它的 bin 子目录。原有游戏文件、日冕安装目录和原战网设置均保留。

手工安装时，退出游戏，备份游戏目录的 RA3.exe，将 prebuilt/RA3.exe 放到游戏目录。将 prebuilt/RA3-Corona 文件夹与游戏目录并列放置，也支持放在游戏目录内部。仅保留一份 RA3-Corona。首次安装请检查游戏和战网路径，按需修改资源选择。此包不含游戏本体、日冕数据、战网客户端和 VC++ 运行库。

如需回退，正常退出后用 previous/RA3.exe 替换游戏目录的 RA3.exe。这是本次加开关之前已验证通过的微软运行库版。original/RA3.exe 是更早的原始 winmm 启动器。不要同时启动两局，也不要在启动过程中强制结束启动器。

## 日志与验证

- 原版在游戏根目录生成 RA3-MSVCR80.log，检查 32 位 MSVCR80 的路径、映像大小和文件 SHA-256。
- 日冕单机写入 RA3-Corona/logs-offline，联机写入 RA3-Corona/logs。start.log 的模块大小仅供初步比对。launcher.log 记录日冕启动和退出结果。联机时可在 NativeDll.dll.txt 中核对 `mod name corona` 和 `LobbyCorona`。检查日志日期，以免误用上次的记录。原始战网日志可能包含个人信息。
- 两种日冕模式都临时给 1.12 游戏进程指定 Wine 内置 WINMM，避免与原版代理重复加载。原版按复选框选择 WINMM。只有游戏专用设置会临时修改，启动检查结束后会恢复。Wine 有时会在路径栏显示本地 WINMM.dll，即使实际采用了 builtin。判断来源以 CrossOver 的 loaddll 记录为准。
- 2026-12-17 在 Intel Mac 的 CrossOver MAIN 容器中，四种启动组合的游戏进程均核对过加载记录，MSVCR80 均为微软 x86 8.0.50727.6229。日冕单机及联机均已确认可进入菜单，联机已识别日冕大厅。没有进行多人对局、长局同步或其他日冕版本测试。
- `tests/check_modes.py` 按游戏进程筛选 CrossOver 单次启动日志。例如 `python3 tests/check_modes.py "MAIN 7.cxlog" --corona --bnet` 检查日冕联机。原版省略 --corona，单机省略 --bnet。

## 开发

启动器源码在 winmm_dll/launcher。使用 32 位 MinGW-w64 GCC，在该目录执行 `make clean && make`。本机使用 GCC 16.2.0，保留原有的 winmm_proxy.dll 资源。日冕的两个 Windows 辅助组件直接取自用户提供的 RA3BattleNetMac v1.0 包，无改动。它们是随包的二进制文件，此项目没有其源码。

无参数或传入 `-ui` 打开选择界面。可选的直接启动参数为 `-vanilla` 或 `-corona`，独立搭配 `-no-bnet` 或 `-bnet`。日冕命令行启动需要已保存有效资源路径。启动参数示例为 `RA3.exe -corona -no-bnet -win -xres 1024 -yres 768`。使用原版启动画面时，点击画面仍可返回选择界面。

本次实测 RA3.exe 的 SHA-256 为 `647f70fb3debc2f4d985c83450533e7b54ce203c0546281d0d678e53d565a375`。
