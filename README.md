# ra3btlc · 红警 3 微软运行库测试版

## 直接替换 RA3.exe

1. 完全退出红警 3 和启动器。在游戏根目录（本机为 `~/Games/RA3`）把原来的 `RA3.exe` 改名为 `RA3-old.exe` 留作备份。
2. 将本项目的 **prebuilt/RA3.exe** 放到原位置。只需要这一个文件，保留原来的 `ra3bn.ini`、`Data` 和战网设置。项目旁的独立交付文件 `RA3.exe` 与此文件相同。
3. 从原来的 CrossOver 快捷方式进入原版 1.12，在主菜单查看游戏根目录的 **RA3-MSVCR80.log**。不需要运行任何 .command 文件。

只通过这个启动器启动的 `RA3_1.12.game` 才会应用新设置。若战网或日冕的其他入口跳过了此 EXE，不能据此判断其运行库。每次测试先确认日志时间为本次启动。

### 如何判断结果

- 最后一行出现 `VERIFIED: Microsoft MSVCR80 8.0.50727.6229 x86` 时，游戏进程报告的 MSVCR80 映像大小和加载路径所对应的文件 SHA-256 都匹配本机的微软 x86 样本。
- 出现 `NOT VERIFIED`、只有启动记录或没有生成新日志时，这一局的运行库尚未得到验证。程序不会为此强制终止游戏。可保留日志进一步排查。
- 这个验证只反映运行库选择，联机是否仍然失步需要实测。

### 恢复旧版

正常退出游戏和启动器后，用备份替换 `RA3.exe` 即可。项目的 `original/RA3.exe` 也与制作时游戏目录中的旧启动器逐字节一致。

## 实现与范围

新编译的启动器沿用 ra3btlc 提交 `520f7bf` 的 winmm 版界面、原内嵌 DLL 和浮点选项。新逻辑位于 `winmm_dll/launcher/NativeCrt.hpp` 和 `main.cpp`，仅对 Wine 下的 1.12 游戏进程启用。

创建游戏进程前，启动器临时在 `HKCU\Software\Wine\AppDefaults\ra3_1.12.game\DllOverrides` 下将 `msvcr80` 和 `*msvcr80` 设为 `native`，覆盖普通和带路径的加载请求。规则见 [Wine 加载顺序源码](https://github.com/wine-mirror/wine/blob/master/dlls/ntdll/unix/loadorder.c)。启动器看到游戏加载 MSVCR80 后恢复先前值，未及时检测到时会在游戏正常结束后恢复。创建游戏失败也会尝试恢复。请勿在启动期间强制结束启动器或同时启动多局，强制结束可能跳过清理。

本版使用容器里现有的微软 VC++ 2005 x86 运行库，不捆绑或替换系统 DLL，不改容器全局的 MSVCR80 设置。微软样本的 SHA-256 为 `0c11873eb674c72e41c9e89c42f5e45bb905bb4417ebbd1b3507355c4042acc6`。

## 源码与其他入口

- Windows 源码位于 `winmm_dll/launcher`，保留 `winmm_proxy.dll` 作为原启动器资源。使用带 32 位 MinGW-w64 工具链的环境可在该目录执行 `make clean && make` 重新构建启动器。许可见该目录的 `LICENSE`。
- 原有的 `启动红警3.command` 仅保留为可选的 CrossOver 诊断入口。它另传 `--dll msvcr80=n` 并将加载器日志摘要写入项目的 `logs/latest.txt`。替换 EXE 的日常用法无须使用此入口。
