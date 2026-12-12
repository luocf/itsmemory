# Robot MemStone 自动化测试平台

## 一键入口

```bash
# 推荐：迭代闭环（实现后跑测试+出报告）
./scripts/run_robot_iteration.sh 1
./scripts/run_robot_iteration.sh 2 --scale 2 --live

./scripts/run_robot_tests.sh offline   # 契约 + 数据集 lint + 门禁（默认）
./scripts/run_robot_tests.sh live      # 要求 gRPC 服务在线
./scripts/run_robot_tests.sh all       # offline，若 :50051 可用再 live

# 量产/发布门禁（推荐发版前；成功后归档证据包）
./scripts/run_robot_release_gate.sh
./scripts/run_robot_release_gate.sh --live   # 可选，需 :50051
# 证据：docs/robot/evidence/LATEST_MANIFEST.json
# 依据：docs/robot/22-Evidence-and-Acceptance.md
```

或直接：

```bash
python3 benchmarks/robot/automock/run_automock.py --offline-only
```

## 平台结构

| 路径 | 作用 |
|------|------|
| `automock/run_automock.py` | 总控：生成→契约→lint→**Agent harness**→可选 live→JSON/JUnit |
| `automock/gates.yaml` | 门禁阈值 |
| `automock/dataset_lint.py` | fixture 完整性检查 |
| `automock/dialogue_agent.py` | 脚本化对话 Agent：`remember` / `recall` 策略→RPC |
| `automock/agent_scenarios/` | Agent 场景（记/不记、显式/隐式召回） |
| `generate_robot_datasets.py` | 扩展测试集生成 |
| `rco_builder.py` | 构造 RCO `robot-0.1`（及遗留 UCO 兼容导出） |
| `robot_adapter.py` | 评测适配器 |
| `../../config/profiles/robot_actions.json` | 动作本体（KnowRob/Voyager 启发） |

控制权与记忆分层说明：`docs/robot/23-Memory-Control-and-Agent-Harness.md`

```bash
# 仅跑 Agent 策略离线校验
python3 benchmarks/robot/automock/dialogue_agent.py
```

报告：

- `benchmarks/benchmark_results/robot/automock_report.json`
- `benchmarks/benchmark_results/robot/junit.xml`

## 测试集（自动生成）

| Suite | 灵感来源 | 测什么 |
|-------|----------|--------|
| `home_recall` | Hydra / ConceptGraphs | 物品-地点回忆 |
| `spatial_multihop` | 场景图多跳 | 关系推理 |
| `object_move_update` | Graphiti / Zep | 位置事实更新 |
| `preference_follow` | Mem0 / Letta | 交互偏好 |
| `multi_user_isolation` | Mem0 scopes | 用户隔离 |
| `session_continuity` | Letta session | 任务会话连续 |
| `skill_hint_reuse` | Voyager / KnowRob | 技能提示复用 |

扩量：

```bash
python3 benchmarks/robot/generate_robot_datasets.py --scale 3
```

## 服务端 live

```bash
./build/neuromem_server -c config/neuromem_robot.conf -a robot
python3 benchmarks/robot/automock/run_automock.py --live
```

## 中间件状态注入

```bash
# 推荐：经 gRPC 注入 C++ PlatformAdapter（需 neuromem_server 在线）
python3 scripts/robot_grpc_state_bridge.py --place home_kitchen --battery 63 --mode assisting --start-session --session-id mission_1
python3 scripts/robot_grpc_state_bridge.py --get

# 备选：写状态文件（服务端 mtime 热加载）
export NEUROMEM_ROBOT_STATE_FILE=/tmp/neuromem_robot_state.json
python3 scripts/robot_state_publisher.py --place home_kitchen --battery 63 --mode assisting
```

融合调研见：`docs/robot/18-OpenSource-Memory-Fusion.md`
