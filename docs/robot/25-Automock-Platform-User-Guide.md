# Robot MemStone 自动化测试平台使用指南

**文档编号：** NM-ROBOT-AUTOMOCK-UG-20261212  
**分支：** `feature/robot-memstone`  
**读者：** 开发、联调、验收  
**关联：** [57 测试集合与方法](./57-Robot-Test-Suites-and-Methods.md)、[17 规划](./17-Robot-MemStone-Plan.md)、[22 证据验收](./22-Evidence-and-Acceptance.md)、[23 控制权](./23-Memory-Control-and-Agent-Harness.md)、[24 Sim HIL](./24-Sim-HIL-Integration.md)、[26 OPC 自动驾驶](./26-OPC-Eval-Autopilot.md)、[27 评测平台 UI](./27-Eval-Platform-UI.md)、[benchmarks/robot/README](../../benchmarks/robot/README.md)

---

## 1. 平台能帮你测什么

自动化测试平台（automock）覆盖四层，由浅到深：

| 层级 | 测什么 | 是否需要 `neuromem_server` |
|------|--------|----------------------------|
| **A. Offline 契约** | RCO schema、租户键、安全策略、产物是否存在 | 否 |
| **B. 数据集** | 自动生成 **19** 套：13 服务核心 + 1 机器狗 + 5 千级包（≥3000 events）+ **严 lint** | 否 |
| **C. Agent 控制面** | 对话 Agent 决定「记不记 / 何时召回」→ RPC 映射 | offline 否；效果断言需 live |
| **D. Sim HIL** | 模拟真机联调：具身状态 + Session + Agent 时间线 | offline 否；live 要服务 |

**不测：** 关节轨迹、SLAM 稠密图、原始相机驱动（摄像头人脸见 itsme 对接规划，不在默认 CI）。

---

## 2. 一分钟上手（推荐体验路径）

在仓库根目录执行：

```bash
# 0) Python 环境（若尚无 venv）
# python3 -m venv benchmarks/.venv && benchmarks/.venv/bin/pip install -r benchmarks/requirements.txt

# 1) 浏览器评测平台（推荐日常主入口）
./scripts/run_robot_eval_platform.sh
# 打开 http://127.0.0.1:8100  → 点「OPC 自动驾驶」或 Offline / Sim HIL

# 2) 无 UI 时的 CLI 等价入口（推荐专用测试集合入口）
./scripts/run_robot_test_suites.sh offline
./scripts/run_robot_test_suites.sh catalog
./scripts/run_robot_opc_autopilot.sh offline
./scripts/run_robot_precommit_gate.sh
./scripts/run_robot_sim_hil.sh
./scripts/run_robot_tests.sh offline
```

> 测什么 / 方法分层见 [57](./57-Robot-Test-Suites-and-Methods.md)；浏览器平台见 [27](./27-Eval-Platform-UI.md)；OPC 见 [26](./26-OPC-Eval-Autopilot.md)。

成功时你会看到类似：

```text
[precommit-gate] OK datasets=18 ... agent_scenarios≥18
[precommit-gate] passed
```

报告位置：

| 文件 | 内容 |
|------|------|
| `benchmarks/benchmark_results/robot/automock_report.json` | 总控 JSON（各 stage 通过与否） |
| `benchmarks/benchmark_results/robot/junit.xml` | JUnit（可给 CI） |
| `benchmarks/benchmark_results/robot/sim_hil_report.json` | Sim HIL live 报告（跑过 live 才有） |
| `data/benchmarks/robot/*.json` | 本次自动生成的记忆测试集 |

---

## 3. 目录与组件地图

```text
benchmarks/robot/
  README.md                 # 短入口
  generate_robot_datasets.py
  generate_robot_scale_pack.py  # 千级包 + LoCoMo/ALFRED/PersonaMem 改编（见文档 54）
  rco_builder.py            # 构造 RCO robot-0.1
  robot_adapter.py          # live 评测适配器
  tenant_policy.py          # home/robot/role 租户键
  automock/
    run_automock.py         # 总控
    gates.yaml              # 门禁阈值
    dataset_lint.py         # 生成数据校验
    dialogue_agent.py       # 记/召回策略 Agent
    agent_scenarios/        # Agent 剧本（*.json）
    sim_hil.py              # 模拟真机联调编排
    sim_hil_missions/       # HIL 任务剧本
    run_sim_hil_live.py     # HIL live 入口
scripts/
  run_robot_tests.sh        # offline|live|all|sim-hil
  run_robot_precommit_gate.sh
  run_robot_sim_hil.sh      # 可自动起 server
  run_robot_release_gate.sh # 量产发布门禁 + 证据包
  install_robot_git_hooks.sh
```

---

## 4. 命令详解

### 4.1 `./scripts/run_robot_tests.sh`

| 参数 | 行为 |
|------|------|
| `offline`（默认） | generate → 契约 → lint → Agent offline → Sim HIL offline → 可选 C++ smoke |
| `live` | 要求 `:50051` 上有 `neuromem_server`；跑 fixture + Agent live + Sim HIL live |
| `sim-hil` | 转调 `run_robot_sim_hil.sh` |
| `all` | 先 offline；若端口已监听则 live，否则尝试 sim-hil 拉起服务 |

示例：

```bash
./scripts/run_robot_tests.sh offline
./scripts/run_robot_tests.sh live
./scripts/run_robot_tests.sh sim-hil
```

### 4.2 `./scripts/run_robot_precommit_gate.sh`

**提交前强制回归。** 内部调用 `run_robot_tests.sh offline`，并检查报告中 stage：

`generate` / `contracts` / `dataset_lint` / `agent_harness` / `sim_hil`

任一失败则非 0 退出。

安装本地 git hook（可选，不改 git config，只复制 hook 文件）：

```bash
./scripts/install_robot_git_hooks.sh
```

### 4.3 `./scripts/run_robot_sim_hil.sh`

模拟「中间件 ↔ 记忆 OS」联调：

1. Offline 校验 `sim_hil_missions/*.json`  
2. 若 `127.0.0.1:50051` 无监听且存在 `./build/neuromem_server`，自动起服务（独立 `data_dir`）  
3. Live 跑 HIL mission（具身注入、Session、Agent 记/召回）

```bash
./scripts/run_robot_sim_hil.sh
./scripts/run_robot_sim_hil.sh --no-start-server   # 不自动起服务
./scripts/run_robot_sim_hil.sh --endpoint=127.0.0.1:50051
```

### 4.4 `./scripts/run_robot_release_gate.sh`

量产/发版口径：offline + prod 配置检查 + C++ smoke，成功则归档证据包。

```bash
./scripts/run_robot_release_gate.sh
./scripts/run_robot_release_gate.sh --live   # 可选
```

证据：`docs/robot/evidence/` 与 `benchmarks/benchmark_results/robot/evidence/`。

### 4.5 直接调 Python 模块

```bash
PYTHON=benchmarks/.venv/bin/python

# 只生成数据集
$PYTHON benchmarks/robot/generate_robot_datasets.py --out data/benchmarks/robot --scale 1

# 只校验生成数据
$PYTHON benchmarks/robot/automock/dataset_lint.py

# 只跑 Agent 策略 offline
$PYTHON benchmarks/robot/automock/dialogue_agent.py

# 只校验 HIL 剧本
$PYTHON benchmarks/robot/automock/sim_hil.py

# HIL live（需服务）
$PYTHON benchmarks/robot/automock/run_sim_hil_live.py --endpoint 127.0.0.1:50051
```

---

## 5. Live 联调前：如何起记忆服务

```bash
# 需已编译
cmake --build build --target neuromem_server -j8

# 机器人域配置 + PlatformAdapter
./build/neuromem_server -c config/neuromem_robot.conf -a robot

# 另开终端
./scripts/run_robot_tests.sh live
# 或
./scripts/run_robot_sim_hil.sh --no-start-server
```

就绪探针：`GetSystemStatus` 应出现 `domain=robot`、`ready=1`、`adapter_bound=1`（见服务日志）。

中间件状态注入示例：

```bash
python3 scripts/robot_grpc_state_bridge.py \
  --place home_kitchen --battery 70 --mode assisting \
  --start-session --session-id mission_demo
python3 scripts/robot_grpc_state_bridge.py --get
```

---

## 6. 数据集（自动生成 + 校验）

### 6.1 谁生成

`run_automock.py` 每次 offline **都会先调用** `generate_robot_datasets.py`，写出：

`data/benchmarks/robot/*.json`（当前 scale=1：**13 套 / ~45 events / ~43 queries**）

### 6.2 套件一览

| 文件 | 测什么 |
|------|--------|
| `home_recall` | 物品-地点回忆 |
| `spatial_multihop` | 空间多跳 |
| `object_move_update` | 位置 supersede |
| `preference_follow` | 偏好连续 |
| `multi_user_isolation` / `multi_home_isolation` / `cross_robot_share` | 租户隔离 |
| `guest_ttl` | 访客 TTL |
| `session_continuity` / `mission_end` | 会话 / 巩固 |
| `skill_hint_reuse` | 技能提示 |
| `visual_object_locate` | 视觉定位摘要 |
| `safety_boundary` | 记忆不驱动 motion |

扩量：

```bash
python3 benchmarks/robot/generate_robot_datasets.py --scale 3
```

### 6.3 lint 校什么

`dataset_lint.py` 校验（失败则门禁红）：

- `domain=robot`、suite 唯一  
- session 必填：`session_id` / `user_id` / `home_id` / `robot_id`  
- event：`context_id` / `raw_text` / `parsed_action` / `place_id`；动作白名单  
- query：类型白名单、非 absent 类 expected 非空  
- `visual_objects` 结构；`context_id` / query id 不重复  

手动：

```bash
benchmarks/.venv/bin/python benchmarks/robot/automock/dataset_lint.py
```

---

## 7. 对话 Agent 测试台（记 / 不记 / 召回）

### 7.1 策略字段

每轮 `policy`：

| 字段 | 取值 | 效果 |
|------|------|------|
| `remember` | true/false | true → `ProcessContext` 且 `persist_memory=true` |
| `recall` | `never` / `always` / `if_needed` | always→`RetrieveMemory`；if_needed→`ProcessContext(persist=false)` |
| `end_session` | bool | `OnSessionEnd` |

原则：**Agent 控记不记、问不问；OS 控怎么记、怎么忆。** 详见 [23](./23-Memory-Control-and-Agent-Harness.md)。

### 7.2 场景目录

`benchmarks/robot/automock/agent_scenarios/`（当前 7 套），例如：

- 记后召回  
- 不记忆不泄漏  
- `persist_memory=false` 临时查询  
- 空间 + 偏好种类  
- **多用户隔离**  
- `decision_path_in` 断言  

自定义：复制一份 JSON，改 `turns`，再跑 `dialogue_agent.py` 或 full automock。

---

## 8. Sim HIL（模拟真机联调）

### 8.1 时间线能力

一步一步模拟：

`assert_ready` → `embodiment` → `session_start` → `agent_turn` → `get_embodiment` → `session_end`

剧本：`automock/sim_hil_missions/`

- `01_morning_patrol_hil`：巡逻见钥匙 → 换房 → 召回  
- `02_charge_and_preference_hil`：低电回充 → 记偏好 → 召回  

### 8.2 自己写 mission

最小结构：

```json
{
  "id": "my_hil",
  "home_id": "home_demo",
  "robot_id": "robot_sim_01",
  "user_id": "alice",
  "role": "host",
  "session_id": "hil_x",
  "steps": [
    { "id": "r", "type": "assert_ready", "expect": { "require_bound": true } },
    { "id": "e", "type": "embodiment", "state": { "place_id": "home_kitchen", "battery_pct": 80, "mode": "assisting" } },
    { "id": "s", "type": "session_start", "session_id": "hil_x" },
    {
      "id": "t1",
      "type": "agent_turn",
      "turn": {
        "id": "w",
        "utterance": "水杯在厨房",
        "parsed_action": "PICK_PLACE",
        "place_id": "home_kitchen",
        "policy": { "remember": true, "recall": "never" },
        "expect": { "rpc": ["ProcessContext"], "must_write": true, "emu_created": true }
      }
    },
    { "id": "end", "type": "session_end" }
  ]
}
```

放入 `sim_hil_missions/` 后，offline / sim-hil 会自动捡到。

---

## 9. 门禁阈值（`gates.yaml`）

关键项（可按项目调）：

```yaml
offline:
  min_fixture_suites: 19
  require_quadruped_suite: true
  # + 千级包 events/queries 下限见 gates.yaml
agent_harness:
  min_scenarios: 18
  require_decision_path_asserts: true
sim_hil:
  min_missions: 2
live:
  min_mean_score: 0.70
  min_emus_created_ratio: 0.85
  require_agent_harness: true
  require_sim_hil: true
```

改阈值后务必再跑 `./scripts/run_robot_precommit_gate.sh`。

---

## 10. 读报告：怎么判断红绿

打开 `automock_report.json`：

```bash
benchmarks/.venv/bin/python - <<'PY'
import json
r=json.load(open("benchmarks/benchmark_results/robot/automock_report.json"))
print("passed=", r.get("passed"))
for k,v in (r.get("stages") or {}).items():
    print(f"  {k}: passed={v.get('passed')} skipped={v.get('skipped')}")
PY
```

| 字段 | 含义 |
|------|------|
| `stages.generate.passed` | 数据集是否写出 |
| `stages.contracts.passed` | RCO/安全/产物契约 |
| `stages.dataset_lint.passed` | 生成数据校验 |
| `stages.agent_harness.passed` | Agent 剧本 offline |
| `stages.sim_hil.passed` | HIL 剧本 offline |
| `stages.live.mean_score` | live fixture 均分（有服务时） |
| `stages.live.agent_harness` / `sim_hil` | live 子报告 |

---

## 11. 常见问题

**Q: live 报连不上 `:50051`？**  
先确认服务日志有 `ready and serving`；或用 `./scripts/run_robot_sim_hil.sh` 自动拉起。Cursor/沙箱环境有时禁止本机 gRPC，请在系统终端跑 live。

**Q: 数据集在哪？要不要提交？**  
生成在 `data/benchmarks/robot/`，一般不入库；**每次 offline 会重建**。以 lint 与报告为准。

**Q: 如何只体验 Agent？**  
```bash
benchmarks/.venv/bin/python benchmarks/robot/automock/dialogue_agent.py
```

**Q: 如何只体验模拟真机？**  
```bash
./scripts/run_robot_tests.sh sim-hil
```

**Q: C++ 单测没跑？**  
需存在 `build/` 且能编出 `test_platform_adapter` 等；`run_robot_tests.sh` 会尝试编译并执行。

**Q: FaceID / 真摄像头？**  
默认平台用 mock/`face_id` 字段即可测记忆侧。真人脸识别对接 **itsme**（独立身份引擎），见后续对接文档规划；不要把人脸向量写入 NeuroMem。

---

## 12. 建议日常节奏

| 场景 | 命令 |
|------|------|
| 日常评测（浏览器） | `./scripts/run_robot_eval_platform.sh` → :8100 |
| 日常评测 / 发现问题（CLI） | `./scripts/run_robot_opc_autopilot.sh offline` |
| 夜间门禁 | `./scripts/run_robot_nightly.sh`（OPC + offline + 可选 live） |
| 改代码后、提交前 | `./scripts/run_robot_precommit_gate.sh` |
| 体验模拟联调 | `./scripts/run_robot_opc_autopilot.sh sim-hil` 或 `./scripts/run_robot_sim_hil.sh` |
| 发版 | `./scripts/run_robot_release_gate.sh` |
| 扩测试集 | `generate_robot_datasets.py --scale N` 后看 lint |
| 加业务 case | 加 `agent_scenarios/` 或 `sim_hil_missions/` JSON |

---

## 13. 验收挂钩

平台是否可用，以 [22 证据与验收](./22-Evidence-and-Acceptance.md) 为准：

- REQ/PRD 表中的 automock 契约名  
- precommit / release gate 退出码 0  
- 证据包内 `automock_report.json` + manifest  

*维护：新增 stage 或剧本目录时，同步改本章 §3/§4 与 `gates.yaml`。*
