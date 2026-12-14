# Robot MemStone 规划与实现路线（NeuroMem → 机器人记忆 OS）

**文档编号：** NM-ROBOT-PLAN-20260325  
**分支：** `feature/robot-memstone`  
**关联：** [33-Robot-Memory-PRD](./33-Robot-Memory-PRD.md)（**需求 SoT**）、[56 形态指南](./56-Form-Factors-Service-Quadruped-Embodied.md)、[ARCHITECTURE_SOURCE_OF_TRUTH](../ARCHITECTURE_SOURCE_OF_TRUTH.md)、[25 Automock](./25-Automock-Platform-User-Guide.md)

---

## 1. 目标

在**不推翻** EMU/SMK/CAR/Entity Graph/遗忘/元记忆内核的前提下，本分支将 NeuroMem 收口为 **Robot MemStone（仅机器人）**：

- 输入：Robot Context Object（RCO / Robot-UCO `robot-0.1`）为一等契约
- 生命周期边界：对外 `session` / `mission`（内部暂映射 `trip_chain_id`）
- 输出：偏好/事实/技能建议（**不直接驱动 motion**）
- 形态：家用/服务机器人 · 机器狗（四足）· 具身状态/ROS（见 [56](./56-Form-Factors-Service-Quadruped-Embodied.md)）
- 评测：`benchmarks/robot/` 为主门禁（仅以 `benchmarks/robot/` 验收）

详细边界见 [20-Robot-Only-Architecture.md](./20-Robot-Only-Architecture.md)。

---

## 2. 原则（ADR 摘要）

| ID | 决策 |
|----|------|
| ADR-R01 | 记忆层只读建议；运动规划/安全层另门控 |
| ADR-R02′ | **本分支固定 `domain=robot`**；固定单一 `domain=robot` |
| ADR-R03′ | 对外 Session API；内部可写 `trip_chain_id`（存储迁移前） |
| ADR-R04 | 复用 CAR 四路 + score-weighted RRF；特征字段由 robot profile 驱动 |
| ADR-R05 | 测试先于实机：JSON fixture → gRPC E2E → CI |
| ADR-R06 | RCO 为一等输入；旧 UCO 解析仅内部兼容 |

---

## 3. 分期 gates

| 阶段 | 范围 | 验收 | 状态 |
|------|------|------|------|
| **R0** | PlatformAdapter、Robot-UCO v0、robot 配置、automock 测试平台与扩展数据集 | 冒烟：构建 + offline automock 绿 | ✅（本分支） |
| **R1** | ParsedAction/Scene 机器人本体、AttentionGate 外置、画像角色迁移 | 家居对话/任务小集 `--disable-fallback` 可跑 | ✅ Round1–2：外置 map + LOCATED_IN supersede + live 绿 |
| **R2** | Place/Object 空间记忆、VMU v2、GraphBoost 空间边 | 「东西在哪」类 case 稳定 | ✅ Round2–6：LOCATED_IN + visual_perception 解析/折叠；`visual_object_locate` live 1.0 |
| **R3** | 安全合规（机器人）、多租户 home/robot_id、proto Session API、机器人语义边界 | 审计可追溯 + Session API + RCO 直通 | ✅ 租户/Session/RCO/OWNED_BY/SESSION/合规审计/状态注入 ✅；CI nightly offline ✅；真机传感器仍待 |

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

## 6. 与其它产品线关系

- **本分支只服务机器人 / 机器狗 / 具身**；配置、API、评测、文档一律机器人语义。
- 本分支 CI **只跑** `benchmarks/robot/`。
- 本分支默认且仅支持 `domain=robot`。

---

## 7. 下一步

R3 收口（20 §3 A–I）已完成。后续按优先级：

1. ~~中间件传感器 JSON 注入~~ → 热加载 / publisher / gRPC（R7–R9）  
2. ~~`session_id` 双写~~ → emu/conversation/visual（R8）  
3. ~~量产门禁~~ → `neuromem_robot_prod.conf` + `run_robot_release_gate.sh` + `GetSystemStatus.ready`（R10）  
4. ~~真机 ROS 节点封装 gRPC bridge~~ → Round17（`integrations/ros2/neuromem_robot_bridge`；CI mock）  
5. ~~`trip_chain_id` 软废弃~~ → Round23（对外仅 `session_id`；列暂留，DROP 另立项）  
6. 发布前固定跑：`./scripts/run_robot_release_gate.sh`（可选 `--live`）  
7. ~~OPC 评测平台 / Nightly~~ → Round14–16（`:8100` + `run_robot_nightly.sh`）  
8. ~~itsme FaceID 骨架 / 可插拔~~ → Round16–17（`NEUROMEM_ITSME_BACKEND`）；~~原生 ctypes~~ → Round20  
9. ~~自托管 nightly live~~ → Round17（`run_robot_nightly_live.sh` + CI `ROBOT_NIGHTLY_LIVE`）  
10. ~~实验室 runner / 厂商插件 / colcon~~ → Round18（文档 30 + `example_vendor_sdk` + ament 包）  
11. ~~Lab Gate / ROS ws / 发版契约~~ → Round19（`run_robot_lab_gate.sh`；PRD-6…9）  
12. ~~开源 FaceID/活体/家居数据集调研~~ → Round21（文档 31 + catalog + harness）  
13. ~~合成 FaceID 管线 + 评测台 FaceID~~ → Round22（`faceid_pipeline`；UI tab；lab 拉取清单）  
14. ~~软件实验室就绪 + session 软废弃~~ → Round23（`run_robot_software_ready.sh`；文档 32；nightly 含 FaceID）  
15. ~~PRD 故事覆盖 + RM 验收矩阵~~ → Round24（Agent 09/10；`rm_acceptance`；证据包挂 PRD）  
16. ~~软件 RC 冻结 + 活体协议脚手架~~ → Round25（`run_robot_rc_freeze.sh`；`liveness_harness`）  
17. ~~实验室环境探测 + trip 迁移备忘~~ → Round26（`lab_env_probe`；文档 35/36）  
18. ~~本地 Live Smoke~~ → Round27（`run_robot_live_smoke.sh`；文档 37；live mean=1.0）  
19. ~~外置 FaceID 库存探测~~ → Round28（`run_robot_faceid_inventory.sh`；文档 38；FACEID_DATASETS）  
20. ~~活体/公平性协议抽样~~ → Round29（`run_robot_protocol_sample.sh`；文档 39；nightly 接入）  
21. ~~trip_chain 双写审计 + spoof 不绑定~~ → Round30（`trip_chain_audit`；Agent 11；文档 40）  
22. ~~记忆有效性证明一页~~ → Round31（`run_robot_effectiveness.sh`；文档 41；EFFECTIVENESS）  
23. ~~实验室路径 Dry-Run 自动化~~ → Round32（layout fixtures；`lab_path_dryrun`；文档 42）  
24. ~~CI / RC 硬化~~ → Round33（workflow；`run_robot_ci_local.sh`；文档 43）  
25. ~~全量自动测试唯一入口~~ → Round34（`run_robot_full_auto_test.sh`；文档 44；CI/precommit）  
26. ~~实验室默认最优方案~~ → Round35（`lab_defaults.json`；文档 45；暂不 DROP）  
27. ~~后续任务一键 bootstrap~~ → Round36（`run_robot_lab_bootstrap.sh`；文档 46；LFW/stand-in）  
28. ~~记忆能力加深（跨 Session / 遗忘 / supersede）~~ → Round37（Agent 12–14；文档 48）  
29. ~~开源融合能力收口（多跳/技能/Mission 边界）~~ → Round38（Agent 15–17；文档 49；`fusion_adoption.json`）  
30. ~~最新事实排序（SUPERSEDES 降权）~~ → Round39（CAR demotion；文档 50）  
31. ~~进程内记忆门禁~~ → Round40（`test_robot_memory_capability_service`；文档 51；沙箱友好）  
32. ~~Live 全量 Agent 加压~~ → Round41（`run_robot_agent_live_all.sh`；文档 52）  
33. ~~Mac 自测 → Orin 迁移路径~~ → Round42（`run_robot_mac_selftest.sh`；文档 53；`lab_defaults.deployment_path`）  
34. ~~千级评测扩展~~ → Round43（`generate_robot_scale_pack.py`；LoCoMo/ALFRED 改编；gates ≥3000；文档 54）  
35. ~~完整 PRD + 缺口分析~~ → 文档 55（评测结果回写；机器狗/召回率等遗漏清单）  
36. ~~机器狗语义套件~~ → Round44（`quadruped_patrol_memory`；PATROL/FOLLOW/DOCK/ZONE_AVOID；Agent 18；关闭 G1）  
37. ~~千级抽样召回报表~~ → Round45（`scale_retrieval_probe`；`SCALE_RETRIEVAL`；关闭 G2）  
38. ~~文档形态化~~ → Round46（`docs/robot/README` + [56](./56-Form-Factors-Service-Quadruped-Embodied.md)）  
39. ~~现行文档去旧叙事~~ → Round46b（仅 robot/机器狗/具身）  
40. ~~删除本分支旧文档~~ → Round46c（移除 `docs/archive/`）  
41. ~~代码去旧域默认~~ → Round46d（client/validator/config；删除非 robot academic benchmarks）  
42. **下一步：** 按 55 §9 关闭 G3–G5；中长期重命名内部字段 / DROP `trip_chain_id`；Mac 自测 / Orin  
43. **可选 P2：** 人脸集实下载；Orin colcon；厂商 itsme；官方 dump 折叠；导航 bag→RCO（G12）  

*维护：阶段完成时更新 §3 状态列，并回写 ARCHITECTURE_SOURCE_OF_TRUTH。*
