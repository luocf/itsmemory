# Robot MemStone 测试集（R0）

## 快速开始

```bash
# 仅契约 + fixture（无需服务）
python3 benchmarks/robot/run_robot_suite.py --offline-only

# 或一键脚本
./scripts/run_robot_tests.sh
```

## 服务端原生（可选）

```bash
./build/neuromem_server -c config/neuromem_robot.conf -a robot
python3 benchmarks/robot/run_robot_suite.py --endpoint localhost:50051 --disable-fallback
```

## 套件

| 文件 | 目的 |
|------|------|
| `home_recall.json` | 物品位置回忆 |
| `preference_follow.json` | 交互偏好 |
| `session_continuity.json` | 任务会话连续 |

报告输出：`benchmarks/benchmark_results/robot/robot_suite_report.json`
