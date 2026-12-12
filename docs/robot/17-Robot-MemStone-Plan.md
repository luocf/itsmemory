# Robot MemStone 规划与实现路线（NeuroMem → 机器人记忆 OS）

**文档编号：** NM-ROBOT-PLAN-20260325  
**分支：** `feature/robot-memstone`  
**关联：** [16-Memory-OS-Fusion](../16-Memory-OS-Fusion-Architecture.md)、[ARCHITECTURE_SOURCE_OF_TRUTH](../ARCHITECTURE_SOURCE_OF_TRUTH.md)、[E2E_TEST_PLAN](../E2E_TEST_PLAN.md)

---

## 1. 目标

在**不推翻** EMU/SMK/CAR/Entity Graph/遗忘/元记忆内核的前提下，把座舱 NeuroMem 演化为 **Robot MemStone**：

- 输入：Robot Context Object（RCO / Robot-UCO v0）
- 生命周期边界：`session` / `mission`（兼容映射 `trip_chain_id`）
- 输出：偏好/事实/技能建议（**不直接驱动 motion**）
- 评测：机器人场景测试集 + 自动化门禁

---

## 2. 原则（ADR 摘要）

| ID | 决策 |
|----|------|
| ADR-R01 | 记忆层只读建议；运动规划/安全层另门控 |
| ADR-R02 | 座舱与机器人用 `domain=cockpit|robot` 配置切换，避免散落 if |
| ADR-R03 | `session_id` 内部可写入现有 `trip_chain_id` 字段（兼容期） |
| ADR-R04 | 复用 CAR 四路 + RRF；特征字段由域 profile 驱动 |
| ADR-R05 | 测试先于实机：JSON fixture → gRPC E2E → CI |

---

## 3. 分期 gates

| 阶段 | 范围 | 验收 | 状态 |
|------|------|------|------|
| **R0** | PlatformAdapter、Robot-UCO v0、robot 配置、automock 测试平台与扩展数据集 | 冒烟：构建 + offline automock 绿 | ✅（本分支） |
| **R1** | ParsedAction/Scene 机器人本体、AttentionGate 外置、画像角色迁移 | 家居对话/任务小集 `--disable-fallback` 可跑 | ✅ Round1–2：外置 map + LOCATED_IN supersede + live 绿 |
| **R2** | Place/Object 空间记忆、VMU v2、GraphBoost 空间边 | 「东西在哪」类 case 稳定 | ✅ Round2–6：LOCATED_IN + visual_perception 解析/折叠；`visual_object_locate` live 1.0 |
| **R3** | 安全合规（机器人）、多租户 home/robot_id、proto v2 Session API | 审计可追溯 + nightly | 🔶 Round4–5：guest TTL + multi-home + host 跨 robot 共享；Session API 仍待 |

---

## 4. 目录约定

```
docs/robot/                 # 机器人方向文档
config/neuromem_robot.conf  # 机器人域配置
src/platform/               # PlatformAdapter（域无关平台钩子）
schemas/robot_uco_v0.json   # RCO 契约
benchmarks/robot/           # 机器人测试集与 runner
data/benchmarks/robot/      # 生成的 fixture（可本地生成）
scripts/run_robot_tests.sh  # 一键自动化入口
.github/workflows/robot-memstone.yml
```

---

## 5. R0 交付清单

- [x] 分支 `feature/robot-memstone`
- [x] 本规划文档 + SoT 索引
- [x] `PlatformAdapter` + `DefaultRobotAdapter`
- [x] `neuromem_robot.conf` + Robot-UCO schema
- [x] `benchmarks/robot/` 数据集生成、适配器、runner
- [x] `benchmarks/robot/automock/` 自动化测试平台（lint/gates/JUnit）
- [x] 扩展 7 套机器人 fixture + `robot_actions.json`
- [x] 开源融合调研 [18-OpenSource-Memory-Fusion.md](./18-OpenSource-Memory-Fusion.md)
- [x] `scripts/run_robot_tests.sh` + GitHub Actions 工作流

---

## 6. 与座舱主线关系

- **主线 cockpit** 继续用 `OemAdapter` + 现有 UCO。
- **robot 分支** 新增并行适配与测试；合并前保持 `domain` 可切换。
- 座舱 benchmark（LoCoMo 等）不删除；机器人套件独立命名空间 `robot_*`。

---

## 7. 下一步（R1 入口）

1. 外置 `config/profiles/robot_task_field_map.json` 驱动 AttentionGate  
2. 扩展 `ParsedAction` 或引入可配置 action 字符串表  
3. 落地 `home_recall` / `object_locate` / `preference_follow` 三类评测任务  

*维护：阶段完成时更新 §3 状态列，并回写 ARCHITECTURE_SOURCE_OF_TRUTH。*
