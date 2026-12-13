# Robot MemStone 迭代闭环（规划 → 实现 → 自动化测试 → 报告）

**分支：** `feature/robot-memstone`  
**入口脚本：** `scripts/run_robot_iteration.sh`

---

## 1. 固定节奏（每一 Round）

```text
Plan  →  Implement  →  Expand fixtures  →  Automock offline
      →  (optional) Live gRPC full  →  Write report  →  Update plan status
      →  Next Round
```

| 步骤 | 产出 | 门禁 |
|------|------|------|
| Plan | Round 目标写进本文件 §3 + 17 号文档 | 目标可测 |
| Implement | 代码/配置 PR 切片 | 编译过 |
| Expand fixtures | `generate_robot_datasets.py` | lint 绿 |
| Automock offline | `automock_report.json` + `junit.xml` | `passed=true` |
| Full/live | 有服务时 `--live` | mean_score / emu ratio |
| Report | `ROUND_REPORT.md` | 归档到 `benchmark_results/robot/rounds/` |
| Retro | 更新 17/18/19 状态 | 明确下一 Round |

---

## 2. 命令速查

```bash
# 单轮离线闭环（默认）
./scripts/run_robot_iteration.sh 1

# 指定 round 号 + 扩量
./scripts/run_robot_iteration.sh 2 --scale 2

# 含 live（需 neuromem_server 在 50051）
./scripts/run_robot_iteration.sh 2 --live
```

---

## 3. Round 看板

| Round | 目标 | 状态 |
|-------|------|------|
| **R0** | PlatformAdapter + automock 脚手架 + 7 套基础集 | ✅ |
| **Round1 (R1-a)** | AttentionGate 外置 task_field_map；动作 profile 贯通；全量报告模板 | ✅ offline（报告 `rounds/round_1/ROUND_REPORT.md`） |
| **Round2 (R1-b)** | 物体位置 supersede 写入图谱边；live 分数门槛上调 | ✅ live mean≈0.72；`object_move_update=1.0`；报告 `rounds/round_2/` |
| **Round3 (R2-a)** | 禁用 robot 快路径吞 EMU；偏好/多用户/安全提分；空间多跳加题 | ✅ live **mean=1.0** / emu_ratio=1.0；报告 `rounds/round_3/` |
| **Round4** | 访客隐私 TTL + multi-home 租户隔离 | ✅ live **mean=1.0** / emu_ratio=1.0；报告 `rounds/round_4/` |
| **Round5** | 同家庭跨 robot 主机共享 + mission-end 巩固 | ✅ live **mean=1.0** / emu_ratio=1.0；报告 `rounds/round_5/` |
| **Round6** | VMU：解析 visual_perception + 视觉定位套件 | ✅ live **mean=1.0**；真 VMU 落库已验证（`Saved VMU` + `[VISUAL]`） |
| **Round7** | 传感器注入热加载 + session 存储软视图 | ✅ `NEUROMEM_ROBOT_STATE_FILE` mtime 热加载；`*_by_session` 视图；ProcessContext 补全 |
| **Round8** | 中间件状态发布器 + `session_id` 列双写 | ✅ `scripts/robot_state_publisher.py`；emu/conv/visual `session_id` 物理列 + trigger |
| **Round9** | gRPC 具身状态注入（C++ 一等 API） | ✅ `UpdateEmbodimentState` / `GetEmbodimentState`；`robot_grpc_state_bridge.py` |
| **Round10** | 量产就绪：prod 配置 / ready 探针 / 发布门禁 | ✅ 门禁绿；证据见 `docs/robot/evidence/` + `22-Evidence-and-Acceptance.md` |
| **Round11** | 控制权文档 + 对话 Agent harness（记/召回）+ `persist_memory` | ✅ `23` 文档；`dialogue_agent` + scenarios；RCO `persist_memory=false` 不落库 |
| **Round12** | 强化数据集 lint + live Agent（多用户 / decision_path） | ✅ lint 严校验；7 Agent 场景 live 绿；mean=1.0 |
| **Round13** | Sim HIL 模拟真机联调（具身+Session+Agent 时间线） | ✅ `sim_hil` + 2 missions；`./scripts/run_robot_sim_hil.sh`；接入 automock |
| **Round14** | OPC 评测自动驾驶（发现→自愈→再测） | ✅ `eval_autopilot` + `run_robot_opc_autopilot.sh` + 文档 26 |
| **Round15** | 浏览器评测平台 UI | ✅ `platform/eval_platform_*` + `:8100` + 文档 27 |
| **Round16** | Nightly/OPC 硬化 + HIL 扩容 + itsme FaceID 骨架 + UI 运营 | ✅ nightly LATEST；HIL×4；`itsme_adapter`；fail-only/证据条 |
| **Round17** | ROS2 bridge + nightly-live + itsme 可插拔后端 | ✅ `integrations/ros2/...`；`run_robot_nightly_live.sh`；`NEUROMEM_ITSME_BACKEND` |
| **Round18** | 实验室 runner + 厂商插件示例 + colcon 包布局 | ✅ 文档 30；`example_vendor_sdk`；ament `setup.py`/launch |
| **Round20** | itsme 原生 ctypes 后端（opaque only） | ✅ `native_ctypes.py` + `build_itsme_native_dylib.sh`；ABI strip 门禁 |
| **Round19** | Lab Gate 总门禁 + ROS ws 脚本 + 发版契约扩容 | ✅ `run_robot_lab_gate.sh`；`setup_neuromem_ros_ws.sh`；PRD-6…9 |
| **Round21** | 开源数据集调研 + FaceID harness | ✅ 文档 31；`open_datasets_catalog.json`；`dataset_harness` / probe 脚本 |
| **Round22** | 合成 FaceID 管线 + 评测台 FaceID 页 | ✅ `generate_faceid_synthetic`；`faceid_pipeline`；UI `faceid` tab |
| **Round23** | 软件实验室就绪 + trip_chain 软废弃 | ✅ `run_robot_software_ready.sh`；文档 32；`session_id_public_only` |
| **Round24** | PRD 故事覆盖 + RM 验收矩阵 | ✅ Agent×10；`rm_acceptance`；证据包 `PRD.md` / `RM_ACCEPTANCE.md` |
| **Round25** | 软件 RC 冻结 + 活体协议脚手架 | ✅ `run_robot_rc_freeze.sh`；文档 34；`liveness_harness`；CI 上传 RM 矩阵 |
| **Round26** | 实验室环境探测 + trip 迁移备忘 | ✅ `lab_env_probe`；文档 35/36；评测台 Lab Env |
| **Round27** | 本地 Live Smoke（mean=1.0） | ✅ `run_robot_live_smoke.sh`；文档 37；LIVE_SMOKE 归档 |
| **Round28** | 外置 FaceID 多数据集库存（RM-E08） | ✅ `faceid_inventory`；文档 38；FACEID_DATASETS；Eval Inventory |
| **Round29** | 活体/公平性协议抽样（P3） | ✅ `protocol_sample`；文档 39；nightly 归档 PROTOCOL_SAMPLE |
| **Round30** | trip_chain 双写审计 + spoof 不绑定 | ✅ `trip_chain_audit`；Agent 11；文档 40；software_ready 扩容 |
| **Round31** | 记忆有效性一页证明 | ✅ `effectiveness`；文档 41；Eval Effectiveness；L1–L4 分层 |
| **Round32** | 实验室路径 Dry-Run 自动化 | ✅ layout fixtures；`lab_path_dryrun`；nightly_live DRY_RUN；文档 42 |
| **Round33** | CI / RC 硬化 | ✅ workflow 扩容；`run_robot_ci_local.sh`；RC 增量契约；文档 43 |
| **Round34** | 全量自动化测试唯一入口 | ✅ `run_robot_full_auto_test.sh`；precommit/CI 强制；文档 44 |
| **Round35** | 实验室默认最优方案固化 | ✅ `lab_defaults.json`；文档 45；不 DROP / DigiFace 主栈 |
| **Round36** | 后续任务一键 bootstrap | ✅ `lab_bootstrap` / `lab_fetch`；文档 46；LAB_BOOTSTRAP |
| **Round37** | 记忆能力加深：跨 Session / 遗忘 / supersede 链 | ✅ Agent 12–14；文档 48 |
| **Round38** | 开源融合收口：多跳 / 技能 / Mission 存活 | ✅ Agent 15–17；文档 49；FUSION_ADOPTION |
| **Round39** | 最新事实排序：SUPERSEDES 降权进 CAR | ✅ `listSupersededEmuIds` + demotion；文档 50 |

---

## 4. Round1 验收清单

- [x] `config/profiles/robot_task_field_map.json`
- [x] AttentionGate 可从配置/环境变量加载外置 map
- [x] automock 输出 Markdown 全量报告
- [x] `scripts/run_robot_iteration.sh` 闭环
- [ ] live 全量（环境有服务时）

---

*每完成一轮：把报告路径与分数贴到本表「状态」列。*
