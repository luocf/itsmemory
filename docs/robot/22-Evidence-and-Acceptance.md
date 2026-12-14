# Robot MemStone 证据与验收依据（有据可查 / 有据可依）

**文档编号：** NM-ROBOT-EVIDENCE-20261212  
**分支：** `feature/robot-memstone`  
**原则：** 任何“已完成 / 可量产”表述必须能追溯到：**需求条目 → 设计依据 → 实现位置 → 可复现门禁 → 报告产物**。  
**需求 SoT：** [33-Robot-Memory-PRD.md](./33-Robot-Memory-PRD.md)（统一 **RM-\***；下文旧 REQ/PRD 仍作历史锚点）。

**理论可查（上层依据，禁止凭空）：**

| 依据层 | 文档 | 回答什么 |
|--------|------|----------|
| 认知科学 | [01](../archive/legacy/01-NeuroMem-AI-Ultimate-Architecture-Design.md) | 为什么是三层记忆 / 印迹 / 巩固 / 遗忘 |
| Memory OS 工程 | [归档：Memory OS §1.3](../archive/legacy/16-Memory-OS-Fusion-Architecture.md) | 理论概念 ↔ 模块 ↔ `src/` 锚点 ↔ ✅/🔶/📋 |
| 开源对照 | [18](./18-OpenSource-Memory-Fusion.md) | Mem0/Graphiti/Letta/场景图等吸收边界 |
| 控制权 / 分层 | [23](./23-Memory-Control-and-Agent-Harness.md) | 记什么、短中长期、Agent vs OS 谁控记/召回 |
| 测试平台用法 | [25](./25-Automock-Platform-User-Guide.md) | 如何跑 automock / Sim HIL / 读报告 |
| OPC 评测闭环 | [26](./26-OPC-Eval-Autopilot.md) | 一人公司：自动发现/自愈/再测 |
| 评测平台 UI | [27](./27-Eval-Platform-UI.md) | 浏览器控制台操作评测/Findings |
| itsme FaceID | [28](./28-Itsme-FaceID-Adapter.md) | opaque face_id；禁止 embedding |
| ROS2 具身桥 | [29](./29-ROS2-NeuroMem-Bridge.md) | 话题→gRPC；CI mock 可复现 |
| 实验室 Runner | [30](./30-Lab-Self-Hosted-Runner.md) | Self-hosted live 证据路径 |
| 本表 | 下文 §2–§5 | 机器人交付是否「有据可依」 |

---

## 1. 如何复核（最短路径）

```bash
# 0) 每次提交前（防回退）
./scripts/run_robot_precommit_gate.sh
# 可选：./scripts/install_robot_git_hooks.sh  → 安装 .git/hooks/pre-commit

# 1) 跑发布门禁（会自动归档证据包）
./scripts/run_robot_release_gate.sh

# 2) 打开最新证据清单
ls -lt benchmarks/benchmark_results/robot/evidence/ | head
cat benchmarks/benchmark_results/robot/evidence/LATEST/EVIDENCE_MANIFEST.json
```

证据包内至少包含：

| 文件 | 用途 |
|------|------|
| `EVIDENCE_MANIFEST.json` | git SHA、时间、门禁结果、契约检查摘要 |
| `automock_report.json` | offline 契约 + lint 原始报告 |
| `junit.xml` | CI/归档用 JUnit |
| `ACCEPTANCE.md` | 本轮需求×证据对照表快照（历史 REQ/PRD） |
| `PRD.md` | 机器人记忆 PRD（RM-\* SoT）快照 |
| `RM_ACCEPTANCE.md` | RM × 契约门禁 + 用户故事覆盖矩阵 |
| `EFFECTIVENESS.md` | 记忆有效性 L1–L4 一页证明（见 [41](./41-Memory-Effectiveness.md)） |

**有效性最短路径：** `./scripts/run_robot_effectiveness.sh`  
**全量自动测试唯一入口：** `./scripts/run_robot_full_auto_test.sh` → `FULL_AUTO_TEST.md`（见 [44](./44-Full-Auto-Test.md)）

---

## 2. 需求 → 设计 → 实现 → 证据

| 需求 ID | 需求摘要 | 设计依据 | 实现位置（可查代码） | 验收证据（可复现） |
|---------|----------|----------|----------------------|--------------------|
| REQ-1 | RCO `robot-0.1` 直通 | [20](./20-Robot-Only-Architecture.md) ADR-R06 | `schemas/robot_uco_v0.json`；`uco_validator.*`；`rco_builder.py` | automock `schema_robot_0_1` / `rco_valid` / 无旧域 shim 契约 |
| REQ-2 | Session API | ADR-R03′ | `proto/neuromem.proto` `OnSession*`；`grpc_server.cpp`；`neuromem_client.py` | automock `session_id_present`；live Round3–6 报告 |
| REQ-3 | 机器人动作本体 | REQ-3 / robot actions | `config/profiles/robot_actions.json`；validator 加载 | `action_profile_loaded` / `action_map_covers_pick_place` |
| REQ-4 | 家居注意力字段 | AttentionGate 外置 map | `robot_task_field_map.json`；`attention_gate.*` | `test_attention_gate_overlay`；`place_id_present` |
| REQ-5 | 记忆不驱动 motion | ADR-R01 | `robot_actions.json` `safety.memory_emits_motion=false` | automock `safety_no_motion` |
| REQ-6 | 多租户 + guest TTL | Mem0 scopes / Round4–5 | `tenant_policy.py`；service tenant scope；prod TTL=72 | `tenant_*` / `guest_scope_format`；`prod_guest_ttl_72` |
| PRD-1 | 具身状态可注入 | Round7–9 | `PlatformAdapter`；`UpdateEmbodimentState`；bridge 脚本 | `test_platform_adapter` / `test_embodiment_service`；`grpc_*` 契约 |
| PRD-2 | 量产配置与就绪 | Round10 / [21](./21-Production-Readiness.md) | `neuromem_robot_prod.conf`；`SystemStatus.ready` | `prod_conf_*`；release gate PASSED；manifest |
| PRD-3 | session 存储可追溯 | ADR-R03′ 迁移窗口 | `session_id` 双写 + `*_by_session` 视图 | emu/conv/visual store 代码；导出 JSON `session_id` |
| PRD-4 | Agent 可控记/召回可测 | [23](./23-Memory-Control-and-Agent-Harness.md) | `automock/dialogue_agent.py` + `agent_scenarios/` | automock `dialogue_agent_harness`；live `agent_harness` |
| PRD-5 | 模拟真机联调可测 | [24](./24-Sim-HIL-Integration.md) | `automock/sim_hil.py` + `sim_hil_missions/`；`run_robot_sim_hil.sh` | automock `sim_hil`；`./scripts/run_robot_sim_hil.sh` |
| PRD-6 | OPC 评测平台可操作 | [26](./26-OPC-Eval-Autopilot.md)/[27](./27-Eval-Platform-UI.md) | `eval_autopilot`；`platform/eval_platform_*` | `:8100`；`opc_autopilot`；`eval_platform_*` 契约 |
| PRD-7 | FaceID 仅 opaque id | [28](./28-Itsme-FaceID-Adapter.md) | `itsme_adapter` + vendor / `native_ctypes` | `itsme_*` / `rco_no_face_embedding`；`itsme_native_strip_biometrics` |
| PRD-7b | 开源集不进记忆内核 | [31](./31-Open-Datasets-Survey.md) | `open_datasets_catalog` + `dataset_harness` | `open_datasets_*` / `faceid_dataset_harness_ok` |
| PRD-7c | 合成 FaceID 管线 | [31](./31-Open-Datasets-Survey.md) / UI FaceID | `generate_faceid_synthetic` + `faceid_pipeline` | `faceid_pipeline_ok` / `eval_platform_faceid_cases` |
| PRD-8b | 软件实验室就绪 | [32](./32-Software-Lab-Ready.md) | `run_robot_software_ready.sh` | `software_ready_*` / SOFTWARE_READY |
| PRD-3b | session 一等 / trip 软废弃 | [20](./20-Robot-Only-Architecture.md) | schema + RCO builder | `session_id_public_only` / `trip_chain_id_not_required` |
| PRD-8 | ROS2 具身桥可封装 | [29](./29-ROS2-NeuroMem-Bridge.md) | `integrations/ros2/neuromem_robot_bridge` | `ros2_bridge_*`；`run_robot_ros_bridge_mock.sh` |
| PRD-9 | 实验室 live 路径可复现 | [30](./30-Lab-Self-Hosted-Runner.md) | `run_robot_nightly_live.sh`；`run_robot_lab_gate.sh` | `LAB_READY.md`；nightly_live LATEST |

非目标（明确不做，避免无验收）：稠密 3D 场景图、非机器人域集合作本分支主门禁。

---

## 3. 分期落地的可追溯提交（基线）

| 里程碑 | 代表提交（主题） | 说明 |
|--------|------------------|------|
| R3 robot-only | `590b89a` | Session API + R3 硬化 |
| ProcessContext 补全 | `72b4aa7` | Adapter → RCO fill-in |
| Round7 热加载 | `3d47b11` | 状态文件 mtime 热加载 |
| Round8 双写 / publisher | `2c531b9` | `session_id` 列 + 文件发布器 |
| Round9 gRPC 注入 | `5f97023` | Update/GetEmbodimentState |
| Round10 量产门禁 | `01b5c47` | prod conf + ready + release gate |

> 复核时以 `git log --oneline feature/robot-memstone` 为准；上表为基线锚点，后续证据包会写入当时的 `git_sha`。

---

## 4. 自动化测试平台：门禁与阈值依据

| 门禁 | 命令 | 阈值依据 | 产物 |
|------|------|----------|------|
| Offline | `run_robot_tests.sh offline` / automock `--offline-only` | `automock/gates.yaml`（suite≥13, queries≥39, events≥44） | `automock_report.json` / `junit.xml` |
| C++ smoke | release gate 内建 | gtest 退出码 0 | 终端日志；证据包记录 targets |
| Release | `run_robot_release_gate.sh` | 本文 §2 + prod 资产存在性 | `evidence/LATEST/` |
| Nightly | `run_robot_nightly.sh` / CI schedule | 同上；可选 live | `benchmark_results/robot/nightly/` |
| Live（可选） | `--live` | `gates.yaml` live：mean≥0.70, emu_ratio≥0.85 | automock live stage |

历史 live 轮次报告目录：`benchmarks/benchmark_results/robot/rounds/round_*`（Round1–6）。

---

## 5. “可量产”判定（有据可依）

同时满足才可声称本分支 **量产就绪（软件交付口径）**：

1. `./scripts/run_robot_release_gate.sh` 退出码 0  
2. `EVIDENCE_MANIFEST.json` 中 `passed=true` 且记录 `git_sha`  
3. `config/neuromem_robot_prod.conf` 中 `guest_ttl_hours = 72`、`domain.name = robot`  
4. `GetSystemStatus.ready` 在绑定 PlatformAdapter 后为 true（见 `test_embodiment_service`）  
5. 本文 §2 表中 REQ-1…6 与 PRD-1…5 对应契约/单测均为绿  
6. （OPC 量产节奏）`./scripts/run_robot_lab_gate.sh` 退出 0 并产出 `lab_gate/LATEST/LAB_READY.md`  
7. （实验室 live）self-hosted runner + `run_robot_nightly_live.sh` 绿（PRD-9；需真机/实验室）  

**不包含：** 具体硬件认证、产线烧录、整机 ROS 驱动联调验收（桥接骨架 PRD-8 已覆盖软件侧）。

---

## 6. 审计日志依据

运行时合规事件（SESSION_* / MEMORY_ERASURE / GUEST_TTL_PURGE / DATA_PORTABILITY / EMBODIMENT_UPDATE）写入 audit lifecycle 日志；导出快照含 robot 域 `session_id`。  
复核路径：服务 `data_dir/audit`（或开发态 `./data/robot_runtime/audit`）。
