"""Single-run Microsoft VC80 selection for the existing CrossOver MAIN installation."""
import argparse
import datetime
import fcntl
import hashlib
import os
from pathlib import Path, PureWindowsPath
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
HOME = Path.home()
CX = HOME / "Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine"
PREFIX = HOME / "Library/Application Support/CrossOver/Bottles/MAIN"
GAME = HOME / "Games/RA3"
LAUNCHER = ROOT / "prebuilt/RA3.exe"
RUNTIME = PREFIX / ("drive_c/windows/winsxs/x86_microsoft.vc80.crt_1fc8b3b9a1e18e3b"
                    "_8.0.50727.6229_none_deadbeef/msvcr80.dll")
EXPECTED = "0c11873eb674c72e41c9e89c42f5e45bb905bb4417ebbd1b3507355c4042acc6"
VERSION = "8.0.50727.6229"
# CrossOver bin/wine resets externally supplied WINEDLLOVERRIDES.
OVERRIDE = "msvcr80=n"
TRACE = "-all,+timestamp,+pid,+loaddll"
GAME_EXE = "ra3_1.12.game"
MODULES = {GAME_EXE, "msvcr80.dll", "msvcp80.dll", "winmm.dll", "nativedll.dll"}
LOAD = re.compile(r'(?:^|:)([0-9a-f]+):[0-9a-f]+:trace:loaddll:\S+\s+Loaded L"([^"]+)"'
                  r' at \S+:\s*(native|builtin)\b', re.I)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def windows_path(path):
    """Resolve through MAIN's existing drives, preferring Y: for the home directory."""
    for drive in ("y:", "z:"):
        base = PREFIX / "dosdevices" / drive
        if base.is_dir():
            try:
                rel = path.resolve().relative_to(base.resolve())
            except ValueError:
                continue
            return str(PureWindowsPath(drive.upper() + "/", *rel.parts))
    raise RuntimeError(f"MAIN 的 Y: 和 Z: 都不能访问 {path}")


def microsoft_file(path):
    """Match the file actually named in the trace, not just its assembly version."""
    if path.drive.lower() != "c:" or not path.is_absolute() or ".." in path.parts:
        return False
    actual = PREFIX.joinpath("drive_c", *path.parts[1:])
    return actual.is_file() and sha256(actual) == EXPECTED


def base_args():
    return [str(CX), "--bottle", "MAIN", "--no-update", "--dll", OVERRIDE,
            "--debugmsg", TRACE]


def game_args(log):
    # The stock ra3btlc launcher finds the SkuDef and game .exe through its working directory.
    return base_args() + ["--wait-children", "--cx-log", str(log), "--no-convert",
                          "--workdir", windows_path(GAME), windows_path(LAUNCHER),
                          "-runver", "1.12"]


def preflight():
    for path in (CX, PREFIX / "user.reg", LAUNCHER, GAME / "Data" / GAME_EXE,
                 GAME / "Data/winmm.dll", GAME / "ra3bn.ini", RUNTIME):
        if not path.is_file():
            raise RuntimeError(f"找不到 {path}")
    if sha256(RUNTIME) != EXPECTED:
        raise RuntimeError("微软 x86 MSVCR80 文件与已核对的版本不符，已停止启动。")
    if not any(GAME.glob("*_1.12.SkuDef")):
        raise RuntimeError("未找到 1.12 的 SkuDef。")
    if sha256(GAME / "Data/winmm.dll") != sha256(ROOT / "prebuilt/winmm.dll"):
        raise RuntimeError("游戏目录的 winmm.dll 与本项目基线不同，未覆盖现有文件。")
    windows_path(GAME)
    windows_path(LAUNCHER)
    # Tests the real CrossOver option parser without launching a Windows program.
    for key, expected in (("WINEDLLOVERRIDES", OVERRIDE), ("WINEPREFIX", str(PREFIX))):
        result = subprocess.run(base_args() + ["--ux-app", "/usr/bin/printenv", key],
                                cwd=GAME, stdout=subprocess.PIPE, text=True, timeout=20)
        if result.returncode or result.stdout.strip() != expected:
            raise RuntimeError(f"CrossOver 预检不符，已停止启动。请检查 {key}。")


class LoadTrace:
    def __init__(self, say):
        self.say = say
        self.pid = None
        self.verified = False
        self.problem = False
        self.seen = set()

    def feed(self, line):
        m = LOAD.search(line)
        if not m:
            if re.search(r"wineserver:|wine:error:|err:module:.*msvcr80", line, re.I):
                self.say(line.strip()[:350])
            return
        pid, raw, mode = m.groups()
        path = PureWindowsPath(raw)
        name = path.name.lower()
        if name not in MODULES:
            return
        if name == GAME_EXE:
            if self.pid is not None and self.pid != pid:
                self.problem = True
                self.say("出现多个游戏进程，无法对本次运行给出唯一结论。")
            self.pid = pid
        if pid != self.pid or m.groups() in self.seen:
            return
        self.seen.add(m.groups())
        self.say(line.strip())
        if name == "msvcr80.dll":
            if mode.lower() == "native" and microsoft_file(path):
                self.verified = True
                self.say(f"已验证：游戏实际加载了微软 x86 MSVCR80 {VERSION}。")
            else:
                self.problem = True
                self.say(f"未通过：游戏加载类型为 {mode}，未确认预期微软文件。请退出，勿作为对照结果。")

    def success(self):
        return self.verified and not self.problem


def launch():
    logs = ROOT / "logs"
    logs.mkdir(exist_ok=True)
    with (logs / "launch.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError("本项目已启动，请先退出上一局。") from None
        result = logs / "latest.txt"
        with result.open("w", encoding="utf-8") as out:
            def say(msg):
                print(msg, flush=True)
                print(msg, file=out, flush=True)
            say(f"{datetime.datetime.now():%Y-%m-%d %H:%M:%S}  MAIN / RA3 1.12 / {OVERRIDE}")
            say("正在启动。请保留此窗口，等待下方的实际加载结果。")
            trace = LoadTrace(say)
            # Only retain the game's selected module records, not a complete Wine log.
            with tempfile.TemporaryDirectory(prefix="ra3-") as tmp:
                raw = Path(tmp) / "loader.log"
                raw.touch()
                with raw.open("rb") as source:
                    proc = subprocess.Popen(game_args(raw), cwd=GAME)
                    pending = b""
                    while True:
                        status = proc.poll()
                        data = source.read(65536)
                        if data:
                            *lines, pending = (pending + data).split(b"\n")
                            for line in lines:
                                trace.feed(line.decode("utf-8", "replace"))
                        elif status is not None:
                            trace.feed(pending.decode("utf-8", "replace"))
                            break
                        else:
                            time.sleep(0.3)
            if not trace.success():
                say("本次未验证微软运行库。没有更改全局 DLL 设置。")
            say(f"CrossOver 退出码 {status}，检查记录保存在 {result}")
            return status or (0 if trace.success() else 1)


def main():
    parser = argparse.ArgumentParser(description="ra3btlc / CrossOver MAIN")
    parser.add_argument("--check", action="store_true", help="仅预检，不启动游戏")
    args = parser.parse_args()
    os.umask(0o077)
    preflight()
    print(f"预检通过。MAIN 已接受 {OVERRIDE}，本机微软 x86 库 {VERSION} 校验通过。")
    if args.check:
        print("没有启动游戏。实际加载结果以游戏进程的日志为准。")
        return 0
    return launch()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"无法完成启动检查：{error}", file=sys.stderr)
        sys.exit(1)
