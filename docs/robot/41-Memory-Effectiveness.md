# 记忆系统有效性如何证明

**文档编号：** NM-ROBOT-EFFECT-20261213  
**关联：** [22 Evidence](./22-Evidence-and-Acceptance.md) · [33 PRD](./33-Robot-Memory-PRD.md) · [25 Automock](./25-Automock-Platform-User-Guide.md)

> **有效性 ≠ 感觉好用。** 本仓库用分层、可复现门禁回答：  
> 「在约定场景下，系统是否按设计完成编码 / 巩固边界 / 召回 / 不记 / 隔离 / Face 边界？」

---

## 1. 一键证据页

```bash
./scripts/run_robot_effectiveness.sh
cat benchmarks/benchmark_results/robot/effectiveness/LATEST/EFFECTIVENESS.md
```

评测台：`:8100` → **Effectiveness**。

---

## 2. 证明层级（由弱到强）

| Layer | 证明什么 | 命令 / 产物 | 当前软件态 |
|-------|----------|-------------|------------|
| **L1** | 契约 + fixture 编解码召回门槛 | automock offline / lint | ✅ |
| **L2** | Agent 记/不记/召回 + PRD 用户故事 | Agent×11 + `RM_ACCEPTANCE` | ✅ |
| **L3** | 具身×Session×Agent 时间线 | Sim HIL×4 | ✅ |
| **L4** | 本机 gRPC live mean/ratio | Live Smoke / `--live` | ✅ 软证据（开发机） |
| **L5** | 实验室常驻 live | self-hosted `nightly_live` | 🔶 待账号/真机 |

**可声称「软件有效」：** L1∧L2∧L3 绿，且 RM P0 无缺口。  
**可声称「本机 live 有效」：** 另加 L4。  
**可声称「实验室有效」：** 另加 L5（本脚本**不会**自动打绿）。

---

## 3. 与剩余规划的关系

| 规划项 | 对有效性的增量 |
|--------|----------------|
| Self-hosted nightly_live | L5 常驻证据 |
| DigiFace/LFW/OULU/RFW 实装 | Face/活体/公平**精度**证据（非 opaque 协议） |
| 厂商 itsme SDK | 真识别链路替换合成/example |
| colcon 真机 | 具身传感真实性 |
| DROP `trip_chain_id` | 存储纯度；不增加「记得住」证据 |

软件侧协议与故事覆盖已齐；**精度与真机**仍依赖实验室资产。

---

## 4. 明确「不证明」

- 开放域闲聊 LLM 质量  
- 厂商 Face 识别 / 活体攻击成功率（需外置集）  
- 功能安全 / 产线认证  
- 稠密 3D 场景图导航  

---

*维护：新增用户故事先加 Agent/HIL，再改本表 CLAIM；禁止只改文案不改门禁。*
