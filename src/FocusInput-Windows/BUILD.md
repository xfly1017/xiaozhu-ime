# 构建说明

> 历史快照（2026-10-17）：本文记录当时的验证与方案，不代表当前共享核心版本。现役架构、构建、安装与验收状态见 `README.md` 和 `docs/CURRENT_RUNTIME.md`。

最后验证：2026-10-17
构建状态：**通过**（桩模式，无 librime）

---

## 1. 前置环境（本机实测）

| 组件 | 版本/路径 | 状态 |
|---|---|---|
| Visual Studio Build Tools | 2022 17.14.37710，`D:\dev\VS2022` | ✅ 已安装 |
| MSVC 工具集 | 14.44.35207（cl 19.44.35229） | ✅ |
| Windows SDK | 10.0.26100.0（含 10.0.22621.0） | ✅ |
| CMake | 3.31.6（VS 内置） | ✅ |
| Ninja | VS 内置 | ✅ |
| librime | **未拉取** | ❌ G3 前置 |

无需额外安装任何大型依赖。

## 2. 为什么用 Ninja 生成器而不是「Visual Studio 17 2022」

在 Git Bash / 类 Unix shell 下，VS 生成器探测编译器会失败：

```
The CXX compiler identification is unknown
No CMAKE_CXX_COMPILER could be found.
```

而链接阶段还会因 PATH 缺 `rc.exe` / `mt.exe`（Windows SDK 工具）失败：

```
RC Pass 1: command "rc /fo ..." failed — no such file or directory
```

解决：`scripts/msvc_env.sh` 注入 `INCLUDE` / `LIB` / `LIBPATH` / `PATH`（含 SDK 的
`bin/<ver>/x64`），并用 Ninja 生成器 + 显式指定 `cl.exe`。

在 **Developer Command Prompt** 中则可直接用 VS 生成器，本项目不依赖该前提。

## 3. 构建指令

### 3.1 最小可复现命令

```bash
cd D:/XiaozhuIME/src/FocusInput-Windows
source scripts/msvc_env.sh
cmake -S . -B build -G Ninja \
  -DCMAKE_MAKE_PROGRAM="$FOCUS_NINJA" \
  -DCMAKE_CXX_COMPILER="$FOCUS_CL" \
  -DCMAKE_BUILD_TYPE=Release \
  -DFOCUS_RIME_FETCH=OFF
cmake --build build
./build/bin/focus_tests.exe
```

### 3.2 推荐：封装脚本

```bash
# 桩模式（当前，无 librime）—— 编译 + 测试
bash scripts/build.sh --clean --test

# 含 librime 完整构建（G3 前置）
bash scripts/fetch-rime.sh
bash scripts/build.sh --with-rime --test

# Debug
bash scripts/build.sh --debug
```

## 4. CMake 选项

| 选项 | 默认 | 说明 |
|---|---|---|
| `FOCUS_BUILD_TSF` | ON | 构建 TSF 前端 DLL |
| `FOCUS_BUILD_ENGINE` | ON | 构建引擎封装 |
| `FOCUS_BUILD_TESTS` | ON | 构建单元测试 |
| `FOCUS_ENABLE_LOGGING` | OFF | Release 默认关闭日志（隐私） |
| `FOCUS_RIME_FETCH` | ON | 缺失时自动 clone librime |
| `FOCUS_RIME_REQUIRED` | OFF | 缺失时是否硬失败 |
| `FOCUS_RIME_VERSION` | 1.17.0 | 版本锁定 |

## 5. 产物

```
build/bin/focus_tsf.dll        TSF 前端（10,752 字节，未注册）
build/bin/focus-register.exe   注册工具（37,888 字节，未执行注册）
build/bin/focus_tests.exe      单元测试（121,856 字节）
build/lib/*.lib                中间静态库
```

## 6. 当前构建的已知限制

**引擎处于桩模式**（`FOCUS_HAS_RIME=0`）：

- 可以编译、跑单测、开发 TSF 与 UI
- **不具备真实候选能力**：`ProcessKey` 恒返回 `kIgnored`，不产生候选、不上屏
- CMake 在此模式下会打印醒目告警，防止误以为已完成 G3

解除条件：`scripts/fetch-rime.sh` + `scripts/build.sh --with-rime`。
届时还需解决 Boost ≥1.83 源码树（librime 的 `install-boost.bat` 或自备 + `BOOST_ROOT`）。

## 7. 环境变量

| 变量 | 默认 | 说明 |
|---|---|---|
| `FOCUS_VS_ROOT` | `/d/dev/VS2022` | VS 安装根 |
| `FOCUS_MSVC_VER` | `14.44.35207` | MSVC 工具集版本 |
| `FOCUS_SDK_VER` | `10.0.26100.0` | Windows SDK 版本 |
| `FOCUS_VERBOSE` | 0 | 设为 1 打印 msvc_env 诊断 |

⚠️ **禁止设置 `RIME_PLUGINS`**：该环境变量会改写 librime 的插件列表，可能注入
许可证不明（甚至 GPL）的组件。CMake 已检测并告警。详见 `docs/LICENSE_AUDIT.md` 风险 R3。

## 8. 回滚方法

```bash
# 清空构建产物（不影响源码与系统）
rm -rf build

# 恢复依赖配置
rm -rf build/CMakeCache.txt build/CMakeFiles

# 完全回滚（若已初始化 git）
git checkout -- .
```

本工程**未修改任何系统设置**（未注册输入法、未写注册表），回滚不涉及系统。
