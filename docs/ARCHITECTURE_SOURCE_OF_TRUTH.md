# itsmemory 架构文档索引（Source of Truth）

**分支：** `feature/robot-memstone`  
**产品：** 家用/服务机器人 · 机器狗（四足）· 具身记忆 OS  

现行文档**只在** [`docs/robot/`](./robot/README.md)。本分支不保留旧版设计稿。

---

## 必读

| 文档 | 用途 |
|------|------|
| [robot/README.md](./robot/README.md) | 文档总入口 |
| [robot/56-Form-Factors-Service-Quadruped-Embodied.md](./robot/56-Form-Factors-Service-Quadruped-Embodied.md) | 三种形态：记什么 / 不记什么 |
| [robot/33-Robot-Memory-PRD.md](./robot/33-Robot-Memory-PRD.md) | 需求 SoT（RM-\*） |
| [robot/55-Complete-PRD-and-Gap-Analysis.md](./robot/55-Complete-PRD-and-Gap-Analysis.md) | 完整能力与缺口 |
| [robot/20-Robot-Only-Architecture.md](./robot/20-Robot-Only-Architecture.md) | RCO / Session / 边界架构 |
| [robot/57-Robot-Test-Suites-and-Methods.md](./robot/57-Robot-Test-Suites-and-Methods.md) | 测试集合与方法（M0–M7） |
| [robot/25-Automock-Platform-User-Guide.md](./robot/25-Automock-Platform-User-Guide.md) | 自动化测试操作手册 |
| [../README.md](../README.md) | GitHub 一页说明 |

---

## 按主题

| 主题 | 文档 |
|------|------|
| 规划 | [17](./robot/17-Robot-MemStone-Plan.md) · [19](./robot/19-Iterative-Dev-Loop.md) |
| 控制权 / Agent | [23](./robot/23-Memory-Control-and-Agent-Harness.md) |
| 具身 HIL / ROS | [24](./robot/24-Sim-HIL-Integration.md) · [29](./robot/29-ROS2-NeuroMem-Bridge.md) |
| FaceID | [28](./robot/28-Itsme-FaceID-Adapter.md) |
| 开源集 / 千级评测 | [31](./robot/31-Open-Datasets-Survey.md) · [54](./robot/54-Thousand-Scale-Eval.md) |
| 测试集合 / 方法 | [57](./robot/57-Robot-Test-Suites-and-Methods.md) · `./scripts/run_robot_test_suites.sh` |
| 有效性 / 全量测试 | [41](./robot/41-Memory-Effectiveness.md) · [44](./robot/44-Full-Auto-Test.md) |
| 量产 / 证据 | [21](./robot/21-Production-Readiness.md) · [22](./robot/22-Evidence-and-Acceptance.md) |
| Mac→Orin | [53](./robot/53-Mac-to-Orin-Migration.md) |
| 开源融合 | [18](./robot/18-OpenSource-Memory-Fusion.md) · [49](./robot/49-OpenSource-Fusion-Adoption.md) |

其余工程与实验室文档见 [robot/README.md](./robot/README.md)。

---

## 口径

- 对外宣称能力必须能在 `docs/robot/` + automock / EFFECTIVENESS 找到锚点。  
- 记忆只输出建议，不驱动运动 / 步态。  
- 人脸仅 opaque `face_id`，原图与 embedding 不入 LTM。
