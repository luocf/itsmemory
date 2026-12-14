# itsmemory · Robot MemStone

家用 / 服务 / 四足机器人的 **记忆 OS**（NeuroMem → Robot MemStone）。

本仓库当前对外分支为 **`feature/robot-memstone`**（不推 `main`）。记忆只输出建议，**不直接驱动运动**。

## 一句话

让机器人在 Session 生命周期内，对人、空间、偏好、任务与巡检语义形成可召回、可更新、可遗忘、可审计的记忆。

## 已有能力（摘要）

| 域 | 能力 |
|----|------|
| 空间 | 物体定位、多跳、位置 supersede、视觉摘要（非原图） |
| 偏好 | 灯光/称呼等偏好 + 最新事实覆盖 |
| 会话 | 会话内回忆、Mission 结束后存活、跨 Session |
| 技能 | 操作提示复用 |
| 机器狗 | 巡逻点 / 跟随距离 / 充电坞 / 禁入区 |
| 安全 | 多用户·多家庭隔离、Guest TTL、Face 仅 opaque id、记忆≠motion |

| 文档 | 说明 |
|------|------|
| [`docs/robot/README.md`](docs/robot/README.md) | **文档总入口**（按形态索引） |
| [`docs/robot/56-Form-Factors-Service-Quadruped-Embodied.md`](docs/robot/56-Form-Factors-Service-Quadruped-Embodied.md) | 服务机器人 / 机器狗 / 具身：各记什么 |
| [`docs/robot/33-Robot-Memory-PRD.md`](docs/robot/33-Robot-Memory-PRD.md) | 需求 SoT（RM-\*） |
| [`docs/robot/55-Complete-PRD-and-Gap-Analysis.md`](docs/robot/55-Complete-PRD-and-Gap-Analysis.md) | 完整能力 + 缺口 |
| [`docs/robot/57-Robot-Test-Suites-and-Methods.md`](docs/robot/57-Robot-Test-Suites-and-Methods.md) | **测试集合 + 方法**（M0–M7） |
| [`docs/ARCHITECTURE_SOURCE_OF_TRUTH.md`](docs/ARCHITECTURE_SOURCE_OF_TRUTH.md) | 全库文档索引（机器人文档置顶） |

## 快速开始（评测）

```bash
# 建议使用仓库内 venv
# python3 -m venv benchmarks/.venv && benchmarks/.venv/bin/pip install -r benchmarks/requirements.txt

# 一键：生成 + offline 门禁 + 目录清单（推荐）
./scripts/run_robot_test_suites.sh offline

# 或看测试集合 catalog
./scripts/run_robot_test_suites.sh catalog

# 有效性一页纸
./scripts/run_robot_test_suites.sh effectiveness
cat benchmarks/benchmark_results/robot/effectiveness/LATEST/EFFECTIVENESS.md
```

更多入口：

| 文档 / 脚本 | 用途 |
|-------------|------|
| [`docs/robot/57-Robot-Test-Suites-and-Methods.md`](docs/robot/57-Robot-Test-Suites-and-Methods.md) | 测什么 / 怎么测 |
| [`docs/robot/25-Automock-Platform-User-Guide.md`](docs/robot/25-Automock-Platform-User-Guide.md) | Automock 操作手册 |
| [`docs/robot/54-Thousand-Scale-Eval.md`](docs/robot/54-Thousand-Scale-Eval.md) | 千级评测 |
| [`benchmarks/robot/README.md`](benchmarks/robot/README.md) | 测试平台短入口 |
| `./scripts/run_robot_mac_selftest.sh` | Mac 自测 |
| `./scripts/run_robot_eval_platform.sh` | 浏览器评测台 `:8100` |

## 分支说明

```text
feature/robot-memstone   ← 本仓库默认使用的机器人分支（已推 GitHub）
main                     ← 本地历史分支，不上传到本远程
```

克隆后请检出机器人分支：

```bash
git clone -b feature/robot-memstone git@github.com:luocf/itsmemory.git
cd itsmemory
```

## 硬边界

- 人脸 **原图 / embedding 不写入** NeuroMem LTM（仅 opaque `face_id`）
- 记忆层 **不发射 motion**；运动由 Planner / 安全层负责
- 不把稠密 SLAM / 步态控制放进记忆内核

## License / 合规

评测与开源数据集使用前请复核各数据集官网 License；仓库不托管真人脸原图。
