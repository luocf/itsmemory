# Robot MemStone 文档入口

**分支：** `feature/robot-memstone`  
**产品口径：** 家用/服务机器人 · 机器狗（四足）· 具身机器人记忆 OS

---

## 先读这三份

| 文档 | 用途 |
|------|------|
| [56-Form-Factors-Service-Quadruped-Embodied](./56-Form-Factors-Service-Quadruped-Embodied.md) | **形态分类**：服务机器人 / 机器狗 / 具身各记什么 |
| [57-Robot-Test-Suites-and-Methods](./57-Robot-Test-Suites-and-Methods.md) | **测试集合 + 方法**（M0–M7 / catalog） |
| [33-Robot-Memory-PRD](./33-Robot-Memory-PRD.md) | 需求 SoT（RM-\*） |
| [55-Complete-PRD-and-Gap-Analysis](./55-Complete-PRD-and-Gap-Analysis.md) | 完整能力 + 评测结果 + 缺口 |

架构与契约：[20-Robot-Only-Architecture](./20-Robot-Only-Architecture.md)  
规划路线：[17-Robot-MemStone-Plan](./17-Robot-MemStone-Plan.md)

---

## 按形态找文档

### A. 家用 / 服务机器人

| 主题 | 文档 |
|------|------|
| 空间 / 偏好 / 技能记忆 | [33 PRD](./33-Robot-Memory-PRD.md) · [23 控制权](./23-Memory-Control-and-Agent-Harness.md) |
| 开源家居改编 / 千级评测 | [54](./54-Thousand-Scale-Eval.md) · [31](./31-Open-Datasets-Survey.md) |
| 测试集合 / 方法 | [57](./57-Robot-Test-Suites-and-Methods.md) · [25 Automock](./25-Automock-Platform-User-Guide.md) |

### B. 机器狗 / 四足

| 主题 | 文档 |
|------|------|
| 巡逻 / 跟随 / 坞站 / 禁区 | [56 §机器狗](./56-Form-Factors-Service-Quadruped-Embodied.md#b-机器狗--四足) |
| 动作本体 | `config/profiles/robot_actions.json`（PATROL/FOLLOW/DOCK/ZONE_AVOID） |
| 评测套件 | `quadruped_patrol_memory` · Agent `18_quadruped_patrol_dock` · [57](./57-Robot-Test-Suites-and-Methods.md) |

### C. 具身机器人（Embodied）

| 主题 | 文档 |
|------|------|
| 具身状态注入 | [56 §具身](./56-Form-Factors-Service-Quadruped-Embodied.md#c-具身机器人-embodied) · [24 Sim HIL](./24-Sim-HIL-Integration.md) |
| ROS2 桥 | [29-ROS2-NeuroMem-Bridge](./29-ROS2-NeuroMem-Bridge.md) |
| Face / 身份 | [28-Itsme-FaceID-Adapter](./28-Itsme-FaceID-Adapter.md) |
| Mac → Orin | [53-Mac-to-Orin-Migration](./53-Mac-to-Orin-Migration.md) |

---

## 其它工程文档

量产 [21](./21-Production-Readiness.md) · 证据 [22](./22-Evidence-and-Acceptance.md) · 有效性 [41](./41-Memory-Effectiveness.md) · 全量测试 [44](./44-Full-Auto-Test.md) · 评测台 [27](./27-Eval-Platform-UI.md) · 开源融合 [18](./18-OpenSource-Memory-Fusion.md)

仓库总索引：[ARCHITECTURE_SOURCE_OF_TRUTH.md](../ARCHITECTURE_SOURCE_OF_TRUTH.md)
