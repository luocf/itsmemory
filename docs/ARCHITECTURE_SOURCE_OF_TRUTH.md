# NeuroMem / itsmemory 架构文档索引（Source of Truth）

**本分支（`feature/robot-memstone`）产品口径：机器人 · 机器狗 · 具身记忆 OS。**  
对外需求与验收以 **`docs/robot/`** 为准；根目录部分文档仍保留座舱历史表述，仅作内核机制参考。

---

## 0. 本分支请从这里读

| 优先级 | 文档 | 用途 |
|--------|------|------|
| **P0 入口** | [robot/README.md](./robot/README.md) | 机器人文档总目录 |
| **P0 形态** | [robot/56-Form-Factors-Service-Quadruped-Embodied.md](./robot/56-Form-Factors-Service-Quadruped-Embodied.md) | 服务机器人 / 机器狗 / 具身分类 |
| **P0 需求** | [robot/33-Robot-Memory-PRD.md](./robot/33-Robot-Memory-PRD.md) | RM-\* 需求 SoT |
| **P0 缺口** | [robot/55-Complete-PRD-and-Gap-Analysis.md](./robot/55-Complete-PRD-and-Gap-Analysis.md) | 完整能力与遗漏 |
| **P0 架构** | [robot/20-Robot-Only-Architecture.md](./robot/20-Robot-Only-Architecture.md) | RCO / Session / 去座舱化 |
| **P0 评测** | [robot/25-Automock-Platform-User-Guide.md](./robot/25-Automock-Platform-User-Guide.md) | 怎么跑自动化测试 |

仓库根 [README.md](../README.md) 面向 GitHub 访客的一页说明。

---

## 1. 机器人 / 机器狗 / 具身文档（现行）

| 层级 | 文档 | 用途 |
|------|------|------|
| **文档入口** | [robot/README.md](./robot/README.md) | 按形态索引 |
| **形态指南** | [robot/56-Form-Factors-…](./robot/56-Form-Factors-Service-Quadruped-Embodied.md) | 三种形态记什么 / 不记什么 |
| **规划** | [robot/17-Robot-MemStone-Plan.md](./robot/17-Robot-MemStone-Plan.md) | R0–R3 与迭代 |
| **架构** | [robot/20-Robot-Only-Architecture.md](./robot/20-Robot-Only-Architecture.md) | RCO 一等、Session API、字段映射 |
| **PRD** | [robot/33](./robot/33-Robot-Memory-PRD.md) · [robot/55](./robot/55-Complete-PRD-and-Gap-Analysis.md) | 需求与缺口 |
| **控制权** | [robot/23-Memory-Control-and-Agent-Harness.md](./robot/23-Memory-Control-and-Agent-Harness.md) | 记/召回谁决定 |
| **具身 HIL** | [robot/24-Sim-HIL-Integration.md](./robot/24-Sim-HIL-Integration.md) | 无 ROS 联调时间线 |
| **ROS2** | [robot/29-ROS2-NeuroMem-Bridge.md](./robot/29-ROS2-NeuroMem-Bridge.md) | 话题 → 具身状态 |
| **FaceID** | [robot/28-Itsme-FaceID-Adapter.md](./robot/28-Itsme-FaceID-Adapter.md) | opaque id；向量不入库 |
| **开源集** | [robot/31-Open-Datasets-Survey.md](./robot/31-Open-Datasets-Survey.md) | Face / 活体 / 家居记忆 |
| **千级评测** | [robot/54-Thousand-Scale-Eval.md](./robot/54-Thousand-Scale-Eval.md) | ≥3000 events；抽样 hit@1 |
| **有效性** | [robot/41-Memory-Effectiveness.md](./robot/41-Memory-Effectiveness.md) | L1–L5 证据 |
| **迁移** | [robot/53-Mac-to-Orin-Migration.md](./robot/53-Mac-to-Orin-Migration.md) | Mac 绿 → Orin |
| **融合对照** | [robot/18](./robot/18-OpenSource-Memory-Fusion.md) · [49](./robot/49-OpenSource-Fusion-Adoption.md) | 开源记忆系统吸收 |
| **量产 / 证据** | [21](./robot/21-Production-Readiness.md) · [22](./robot/22-Evidence-and-Acceptance.md) | 发布门禁与证据包 |
| **测试短入口** | [../benchmarks/robot/README.md](../benchmarks/robot/README.md) | automock 命令 |

其余 `docs/robot/19`–`54` 工程/实验室文档见 [robot/README.md](./robot/README.md)。

---

## 2. 内核与历史文档（参考，非本分支产品 SoT）

> **警告：** 下列文档标题或正文可能仍写「座舱 / 行程 / 车规」。  
> 在本分支实现与验收时，**产品语义以 §1 机器人文档为准**；此处仅复用 EMU/CAR/合规等机制说明。

| 层级 | 文档 | 用途（本分支视角） |
|------|------|-------------------|
| 战略 / 总览 | [01-NeuroMem-AI-Ultimate-Architecture-Design.md](./01-NeuroMem-AI-Ultimate-Architecture-Design.md) | 认知科学骨架；**产品叙事已过时（座舱）** |
| 工程蓝图 | [10-Architecture-Blueprint.md](./10-Architecture-Blueprint.md) | C4 / 目录；部署场景请改读 robot/20 |
| 融合演进 | [16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md) | Memory OS 模块映射（仍有效） |
| 数据流 | [12-Module-DataFlow-Topology-Reference.md](./12-Module-DataFlow-Topology-Reference.md) | Dashboard 拓扑 |
| 模块详设 | [02](./02-Memory-Engram-Lifecycle-Engine-Detail-Design.md) / [04](./04-Context-Aware-Retrieval-Engine-Detail-Design.md) / [06](./06-User-Profile-Engine-Detail-Design.md) | EMU / CAR / 画像 |
| 旧 E2E / 基准 | [E2E_TEST_PLAN.md](./E2E_TEST_PLAN.md)、[14-Benchmark-Testing-Guide.md](./14-Benchmark-Testing-Guide.md) | **改用** [robot/25](./robot/25-Automock-Platform-User-Guide.md) + `benchmarks/robot` |
| 车规 / 座舱合规 | [12-ISO26262](./12-ISO26262-ASILB-Assessment.md) 等 | 历史车规材料；机器人合规见 robot 安全条款 + DPIA 通用部分 |

---

## 3. 基准报告强制字段

任何对外或 CI 存档的评测报告应注明：

- Git **commit**（短 SHA）与分支 `feature/robot-memstone`
- 数据目录（`data/benchmarks/robot/`）及生成命令
- 是否 live / `--disable-fallback`
- 形态标签（如适用）：`service` / `quadruped` / `embodied`

---

## 4. 实现基线（本分支）

| 层 | 状态 | 复核入口 |
|----|------|----------|
| 服务机器人记忆 | ✅ | robot/33 · fixtures 核心套件 |
| 机器狗语义 | ✅ Round44 | robot/56 §B · `quadruped_patrol_memory` |
| 具身状态 / HIL / ROS | ✅ 软件路径 | robot/24 · 29 · 53 |
| 千级评测 + 抽样召回 | ✅ Round43/45 | robot/54 · SCALE_RETRIEVAL |
| 座舱产品路径 | ❌ 本分支不做 | — |

**口径：** 对外宣称能力必须能在 `docs/robot/` + automock / EFFECTIVENESS 找到锚点。

---

## 5. 外部参考（非本仓库 SoT）

开源记忆系统与数据集调研见 [robot/18](./robot/18-OpenSource-Memory-Fusion.md)、[robot/31](./robot/31-Open-Datasets-Survey.md)。
