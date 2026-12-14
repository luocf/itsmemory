# Robot MemStone 文档入口（本分支 SoT）

**分支：** `feature/robot-memstone`  
**产品口径：** 家用/服务机器人 · 机器狗（四足）· 具身机器人记忆 OS  
**不作为本分支产品目标：** 座舱 / 车机 / trip 行程主线（根目录历史文档仅供内核复用参考）

---

## 先读这三份

| 文档 | 用途 |
|------|------|
| [56-Form-Factors-Service-Quadruped-Embodied](./56-Form-Factors-Service-Quadruped-Embodied.md) | **形态分类**：服务机器人 / 机器狗 / 具身机器人各记什么 |
| [33-Robot-Memory-PRD](./33-Robot-Memory-PRD.md) | 需求 SoT（RM-\*） |
| [55-Complete-PRD-and-Gap-Analysis](./55-Complete-PRD-and-Gap-Analysis.md) | 完整能力 + 评测结果 + 缺口 |

架构与契约：[20-Robot-Only-Architecture](./20-Robot-Only-Architecture.md)  
规划路线：[17-Robot-MemStone-Plan](./17-Robot-MemStone-Plan.md)

---

## 按形态找文档

### A. 家用 / 服务机器人（操作臂 / 轮式家务）

| 主题 | 文档 |
|------|------|
| 空间 / 偏好 / 技能记忆 | [33 PRD §记忆内容](./33-Robot-Memory-PRD.md) · [23 控制权](./23-Memory-Control-and-Agent-Harness.md) |
| 开源家居改编 | [54 千级评测](./54-Thousand-Scale-Eval.md) · [31 开源集](./31-Open-Datasets-Survey.md) |
| 测试怎么跑 | [25 Automock](./25-Automock-Platform-User-Guide.md) |

### B. 机器狗 / 四足

| 主题 | 文档 |
|------|------|
| 巡逻 / 跟随 / 坞站 / 禁区 | [56 §机器狗](./56-Form-Factors-Service-Quadruped-Embodied.md#b-机器狗--四足) |
| 动作本体 | `config/profiles/robot_actions.json`（PATROL/FOLLOW/DOCK/ZONE_AVOID） |
| 评测套件 | `quadruped_patrol_memory` · Agent `18_quadruped_patrol_dock` |

### C. 具身机器人（Embodied：状态 · ROS · HIL）

| 主题 | 文档 |
|------|------|
| 具身状态注入 | [56 §具身](./56-Form-Factors-Service-Quadruped-Embodied.md#c-具身机器人-embodied) · [24 Sim HIL](./24-Sim-HIL-Integration.md) |
| ROS2 桥 | [29-ROS2-NeuroMem-Bridge](./29-ROS2-NeuroMem-Bridge.md) |
| Face / 身份 | [28-Itsme-FaceID-Adapter](./28-Itsme-FaceID-Adapter.md) |
| Mac → Orin | [53-Mac-to-Orin-Migration](./53-Mac-to-Orin-Migration.md) |

---

## 历史座舱文档怎么用

根目录 `docs/01`、`12-ISO26262`、旧 E2E 等仍含「座舱 / 行程」措辞，在本分支中：

- **内核机制**（EMU/CAR/Graph）可参考  
- **产品语义、验收门禁、对外 API** 一律以 **`docs/robot/`** 为准  
- 索引总表见仓库根 [ARCHITECTURE_SOURCE_OF_TRUTH.md](../ARCHITECTURE_SOURCE_OF_TRUTH.md)（已把机器人文档置顶）
