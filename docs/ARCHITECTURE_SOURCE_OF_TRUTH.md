# NeuroMem 架构文档索引（Source of Truth）

本文档是架构与评测相关文档的**唯一入口**，避免多份设计稿口径不一致。实现代码前以本节所列文档为准；代码落地后同步更新对应章节的状态标注（已实现 / 规划中）。

---

## 文档层级

| 层级 | 文档 | 用途 |
|------|------|------|
| **战略 / 总览** | [01-NeuroMem-AI-Ultimate-Architecture-Design.md](./01-NeuroMem-AI-Ultimate-Architecture-Design.md) | 设计哲学、认知科学映射、三层四引擎 |
| **工程蓝图** | [10-Architecture-Blueprint.md](./10-Architecture-Blueprint.md) | C4 拓扑、部署、ADR、目录结构 |
| **融合演进（必读）** | [16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md) | Memory OS 思想对齐、**§1.3 理论→模块映射**、P0–P3 状态（v1.1：已落地） |
| **数据流** | [12-Module-DataFlow-Topology-Reference.md](./12-Module-DataFlow-Topology-Reference.md) | Runtime Dashboard 模块拓扑与边说明 |
| **模块详设** | [02](./02-Memory-Engram-Lifecycle-Engine-Detail-Design.md) / [04](./04-Context-Aware-Retrieval-Engine-Detail-Design.md) / [06](./06-User-Profile-Engine-Detail-Design.md) 等 | 生命周期、CAR、画像等 |
| **评测与 E2E** | [E2E_TEST_PLAN.md](./E2E_TEST_PLAN.md)、[14-Benchmark-Testing-Guide.md](./14-Benchmark-Testing-Guide.md) | 数据集、门禁、看板 |
| **机器人记忆 PRD** | [robot/33-Robot-Memory-PRD.md](./robot/33-Robot-Memory-PRD.md) | **需求 SoT（RM-\*）**；旧 REQ/PRD 对照；非目标与开放项 |
| **完整 PRD + 缺口** | [robot/55-Complete-PRD-and-Gap-Analysis.md](./robot/55-Complete-PRD-and-Gap-Analysis.md) | 评测结果、扩展 RM、遗漏 G1–G12、机器狗结论 |
| **机器人方向** | [robot/17-Robot-MemStone-Plan.md](./robot/17-Robot-MemStone-Plan.md) | Robot MemStone 规划（R0–R3）、适配层与测试门禁；分支 `feature/robot-memstone` |
| **机器人-only 架构** | [robot/20-Robot-Only-Architecture.md](./robot/20-Robot-Only-Architecture.md) | 本分支去座舱化：RCO 一等、Session API、字段映射 |
| **机器人量产就绪** | [robot/21-Production-Readiness.md](./robot/21-Production-Readiness.md) | prod 配置、ready 探针、发布门禁脚本 |
| **机器人证据与验收** | [robot/22-Evidence-and-Acceptance.md](./robot/22-Evidence-and-Acceptance.md) | 需求→实现→门禁→报告的可核验对照；证据清单 |
| **记忆控制权 / Agent 台** | [robot/23-Memory-Control-and-Agent-Harness.md](./robot/23-Memory-Control-and-Agent-Harness.md) | 短中长期、记什么、谁控制记/召回；对话 Agent 测试台 |
| **模拟真机联调** | [robot/24-Sim-HIL-Integration.md](./robot/24-Sim-HIL-Integration.md) | 中间件具身+Session+Agent 时间线；无 ROS 的 HIL 替代 |
| **自动化测试使用指南** | [robot/25-Automock-Platform-User-Guide.md](./robot/25-Automock-Platform-User-Guide.md) | **怎么跑、怎么读报告、怎么加 case（详细）** |
| **OPC 评测自动驾驶** | [robot/26-OPC-Eval-Autopilot.md](./robot/26-OPC-Eval-Autopilot.md) | 一人公司：发现→分类→安全自愈→再测→证据 |
| **评测平台 UI** | [robot/27-Eval-Platform-UI.md](./robot/27-Eval-Platform-UI.md) | 浏览器控制台 :8100（跑评测 / Findings / 自愈） |
| **itsme FaceID 适配** | [robot/28-Itsme-FaceID-Adapter.md](./robot/28-Itsme-FaceID-Adapter.md) | 身份 opaque face_id；向量不进 NeuroMem |
| **ROS2 具身桥** | [robot/29-ROS2-NeuroMem-Bridge.md](./robot/29-ROS2-NeuroMem-Bridge.md) | 真机话题 → UpdateEmbodimentState（含 CI mock） |
| **实验室 Runner** | [robot/30-Lab-Self-Hosted-Runner.md](./robot/30-Lab-Self-Hosted-Runner.md) | Self-hosted nightly LIVE + colcon / itsme 接线；`run_robot_lab_gate.sh` |
| **开源数据集调研** | [robot/31-Open-Datasets-Survey.md](./robot/31-Open-Datasets-Survey.md) | FaceID/活体/家居记忆开源集；catalog + harness；合成管线 / 评测台 FaceID 页 |
| **千级记忆评测** | [robot/54-Thousand-Scale-Eval.md](./robot/54-Thousand-Scale-Eval.md) | ≥3000 events；LoCoMo/ALFRED 改编；`live_skip` 千级包 |
| **软件实验室就绪** | [robot/32-Software-Lab-Ready.md](./robot/32-Software-Lab-Ready.md) | 无 Runner 的 SOFTWARE_READY；`trip_chain_id` 软废弃 |
| **软件 RC 冻结** | [robot/34-Software-RC-Freeze.md](./robot/34-Software-RC-Freeze.md) | 打标签前 RC_FREEZE；活体协议脚手架 |
| **实验室环境探测** | [robot/35-Lab-Env-Probe.md](./robot/35-Lab-Env-Probe.md) | P2 缺口可视化（数据集/runner/ROS/live） |
| **trip_chain 迁移备忘** | [robot/36-TripChain-Migration-Notes.md](./robot/36-TripChain-Migration-Notes.md) | P3 DROP 前步骤（未执行） |
| **trip_chain 双写审计** | [robot/40-TripChain-DualWrite-Audit.md](./robot/40-TripChain-DualWrite-Audit.md) | 迁移步骤 1：静态双写门禁（无 DROP） |
| **记忆有效性证明** | [robot/41-Memory-Effectiveness.md](./robot/41-Memory-Effectiveness.md) | L1–L5 分层证据；EFFECTIVENESS 一页 |
| **实验室路径 Dry-Run** | [robot/42-Lab-Path-DryRun.md](./robot/42-Lab-Path-DryRun.md) | 布局夹具自动化；真数据可替换 |
| **CI / RC 硬化** | [robot/43-CI-and-RC-Hardening.md](./robot/43-CI-and-RC-Hardening.md) | Actions + 本地 CI 镜像 + RC 增量契约 |
| **全量自动测试** | [robot/44-Full-Auto-Test.md](./robot/44-Full-Auto-Test.md) | 唯一入口 `run_robot_full_auto_test.sh` |
| **实验室默认决策** | [robot/45-Lab-Defaults-Decision.md](./robot/45-Lab-Defaults-Decision.md) | 人脸集/SDK/colcon/DROP 已选最优默认 |
| **实验室 Bootstrap** | [robot/46-Lab-Bootstrap.md](./robot/46-Lab-Bootstrap.md) | 后续可自动项一键；LAB_BOOTSTRAP 列人工剩余 |
| **记忆能力加压** | [robot/48-Memory-Capability-Stress.md](./robot/48-Memory-Capability-Stress.md) | 跨 Session / 遗忘 / supersede 链 Agent 场景 |
| **开源融合采纳** | [robot/49-OpenSource-Fusion-Adoption.md](./robot/49-OpenSource-Fusion-Adoption.md) | Mem0/Graphiti/Letta/场景图/Voyager → 可测场景 |
| **最新事实排序** | [robot/50-Latest-Fact-Ranking.md](./robot/50-Latest-Fact-Ranking.md) | SUPERSEDES 目标 EMU 在 CAR 融合中降权 |
| **本地 Live Smoke** | [robot/37-Local-Live-Smoke.md](./robot/37-Local-Live-Smoke.md) | 无 runner 的 live E2E 软证据（RM-Q12） |
| **FaceID 数据集库存** | [robot/38-FaceID-Dataset-Inventory.md](./robot/38-FaceID-Dataset-Inventory.md) | 外置 DigiFace/LFW/OULU 探测报表（RM-E08） |
| **活体/公平性抽样** | [robot/39-Protocol-Sample.md](./robot/39-Protocol-Sample.md) | 分层 live/spoof + RFW-style cohort spot-check |
| **开源融合** | [robot/18-OpenSource-Memory-Fusion.md](./robot/18-OpenSource-Memory-Fusion.md) | Mem0/Graphiti/Letta/场景图/KnowRob 等所长映射 |
| **机器人自动化测试** | [../benchmarks/robot/README.md](../benchmarks/robot/README.md) | automock 短入口；细节见 25 号文档 |
| **迭代闭环** | [robot/19-Iterative-Dev-Loop.md](./robot/19-Iterative-Dev-Loop.md) | Plan→实现→测试→报告 Round 节奏 |

---

## 基准报告强制字段

任何对外或 CI 存档的 `benchmark_summary.json` / 看板截图应注明：

- Git **commit**（短 SHA）
- **数据目录**（`data/benchmarks/` 或 `data/benchmarks/scaled/`）及生成命令
- 是否 **`--disable-fallback`**（必须为 true 才算服务端原生 E2E）
- 架构文档版本：**16 号文档 v1.1** — **P0–P3 ✅**（可选 LLM Rerank / FaceID 绑定仍为 📋）

---

## 实现基线（2026-12-12）

| 层 | 状态 | 复核入口 |
|----|------|----------|
| 认知科学骨架（01） | ✅ 映射到三层四引擎 | [01 §1.2](./01-NeuroMem-AI-Ultimate-Architecture-Design.md) |
| Memory OS 融合（16） | ✅ P0–P3 | [16 §1.3 / §7](./16-Memory-OS-Fusion-Architecture.md) |
| 机器人开源对照（18） | ✅ Round0–10 能力面 | [18](./robot/18-OpenSource-Memory-Fusion.md) |
| 软件量产证据（22） | ✅ release gate + 证据包 | [22](./robot/22-Evidence-and-Acceptance.md) |

**口径：** 「理论可查」= 01/16/18；「有据可依」= 22 + `src/` 锚点。禁止无文档/无代码依据的能力宣称。

---

## 外部参考（非本仓库 SoT）

- [gbrain](https://github.com/garrytan/gbrain) — 通用 Agent 记忆大脑（混合检索、自生长图谱、时间线事实）；NeuroMem 吸收其**思想子集**，不复制 Markdown/Git 双写形态。对照说明见 [16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md) 第二章。
- Mem0 / Graphiti / Letta / 场景图等 — 见 [robot/18-OpenSource-Memory-Fusion.md](./robot/18-OpenSource-Memory-Fusion.md)。

---

*维护：新增 ADR、CAR/图谱/API 变更时，先改 16 号文档与对应模块详设，再改本索引；机器人交付变更同步 22 号证据表。*
