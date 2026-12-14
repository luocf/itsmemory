# Robot MemStone 自动化测试平台

> **测试集合与方法：** [`docs/robot/57-Robot-Test-Suites-and-Methods.md`](../../docs/robot/57-Robot-Test-Suites-and-Methods.md)  
> **Automock 手册：** [`docs/robot/25-Automock-Platform-User-Guide.md`](../../docs/robot/25-Automock-Platform-User-Guide.md)

## 一键入口

```bash
# 机器人专用测试集合（推荐）
./scripts/run_robot_test_suites.sh catalog
./scripts/run_robot_test_suites.sh offline
./scripts/run_robot_test_suites.sh all

# 浏览器评测平台（日常主入口）
./scripts/run_robot_eval_platform.sh   # http://127.0.0.1:8100

# OPC 评测自动驾驶 CLI（发现→分类→安全自愈→再测）
./scripts/run_robot_opc_autopilot.sh offline
./scripts/run_robot_opc_autopilot.sh all

# 夜间门禁（归档 nightly/LATEST）
./scripts/run_robot_nightly.sh
# 自托管强制 live
./scripts/run_robot_nightly_live.sh
# ROS bridge 映射冒烟（无 rclpy）
./scripts/run_robot_ros_bridge_mock.sh
# 软件实验室总门禁 → LAB_READY.md
./scripts/run_robot_lab_gate.sh
# ROS 工作空间布局（colcon 可选）
./scripts/setup_neuromem_ros_ws.sh

# 提交前强制回归（防回退；本地可安装 hook）
./scripts/run_robot_precommit_gate.sh
./scripts/install_robot_git_hooks.sh   # 复制到 .git/hooks/pre-commit

# 推荐：迭代闭环（实现后跑测试+出报告）
./scripts/run_robot_iteration.sh 1
./scripts/run_robot_iteration.sh 2 --scale 2 --live

./scripts/run_robot_tests.sh offline   # 生成数据集 + 契约 + lint + Agent + Sim HIL offline + C++ smoke
./scripts/run_robot_tests.sh live      # 要求 gRPC 服务在线（含 Sim HIL live）
./scripts/run_robot_tests.sh sim-hil   # 模拟真机联调（可自动拉起本地 server）
./scripts/run_robot_tests.sh all       # offline，若 :50051 可用再 live / 否则跑 sim-hil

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
| `automock/sim_hil.py` | **模拟真机联调**：具身注入 + Session + Agent 时间线 |
| `automock/sim_hil_missions/` | HIL mission 剧本 |
| `scripts/run_robot_sim_hil.sh` | 一键 Sim HIL（可自动起 `neuromem_server`） |
| `generate_robot_datasets.py` | 核心 14 套（含机器狗）+ 默认千级包生成 |
| `generate_robot_scale_pack.py` | 千级家居模板 + LoCoMo/ALFRED 改编（`live_skip`） |
| `docs/robot/54-Thousand-Scale-Eval.md` | 千级评测入口与门禁说明 |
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

## 数据集构建（已可自动化）

**状态：可用。** `run_automock.py` 每次 offline 都会先调用 `generate_robot_datasets.py`，写出 `data/benchmarks/robot/*.json`（当前 scale=1：**13 套 / ~45 events / ~43 queries**），再跑 lint 门禁；**不必手写 fixture**。

| Suite | 灵感来源 | 测什么 |
|-------|----------|--------|
| `home_recall` | Hydra / ConceptGraphs | 物品-地点回忆 |
| `spatial_multihop` | 场景图多跳 | 关系推理 |
| `object_move_update` | Graphiti / Zep | 位置事实更新 |
| `preference_follow` | Mem0 / Letta | 交互偏好 |
| `multi_user_isolation` / `multi_home_isolation` / `cross_robot_share` | Mem0 scopes | 租户隔离 |
| `guest_ttl` | 隐私 TTL | 访客过期清除 |
| `session_continuity` / `mission_end` | Letta session | 任务会话连续 / 巩固 |
| `skill_hint_reuse` | Voyager / KnowRob | 技能提示复用 |
| `visual_object_locate` | 场景图 / VMU | 视觉定位 |
| `safety_boundary` | ADR-R01 | 记忆不驱动 motion |

另：**Agent 对话场景**（记/不记、何时召回）在 `automock/agent_scenarios/`（当前 6 套），不依赖上述 JSON fixture。

扩量：

```bash
python3 benchmarks/robot/generate_robot_datasets.py --scale 3
# 或
./scripts/run_robot_tests.sh offline   # 内部已自动 generate + lint
```

| 能力 | offline | live（需 `:50051`） |
|------|---------|---------------------|
| 数据集生成 + lint | ✅ | — |
| RCO/契约 / Agent 策略映射 | ✅ | — |
| 记忆写入/召回效果 | 部分（策略 RPC） | ✅ `robot_adapter` + Agent live（含多用户隔离 / `decision_path`） |
| 生成数据校验 | ✅ `dataset_lint`（必填、动作、query type、suite 唯一、visual） | — |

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
