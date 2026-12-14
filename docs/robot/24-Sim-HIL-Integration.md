# 模拟真机联调（Sim HIL）— 具身路径

**文档编号：** NM-ROBOT-SIMHIL-20261212  
**分支：** `feature/robot-memstone`  
**目的：** 在无 ROS/真机时，用自动化测试平台复现「中间件 ↔ 记忆 OS」联调路径。  
**形态：** 服务机器人 / 机器狗 **共用** 本节具身状态注入；形态差异在动作与 fixture，见 [56](./56-Form-Factors-Service-Quadruped-Embodied.md#c-具身机器人-embodied)。

---

## 1. 模拟什么

| 真机侧 | Sim HIL 对应 |
|--------|----------------|
| 定位 / 电池 / 模式 | `UpdateEmbodimentState` / `GetEmbodimentState` |
| 任务启停 | `OnSessionStart` / `OnSessionEnd` |
| 对话 Agent 记/召回 | `dialogue_agent` 策略 → `ProcessContext` / `RetrieveMemory` |
| 就绪探针 | `GetSystemStatus.ready` / `platform_adapter_bound` |
| 感知摘要 | RCO `visual_objects` / `nearby_objects`（非原始相机流） |

**不模拟：** 关节轨迹、SLAM 稠密图、真实相机驱动。

---

## 2. 入口

```bash
# 仅校验 mission 剧本（offline）
python3 benchmarks/robot/automock/sim_hil.py

# 一键：有服务则 live Sim HIL，无则只 offline（可自动拉起本地 server）
./scripts/run_robot_sim_hil.sh
./scripts/run_robot_sim_hil.sh --no-start-server   # 不自动起服务

# 纳入 automock
./scripts/run_robot_tests.sh offline   # 含 sim_hil offline
./scripts/run_robot_tests.sh live      # 含 sim_hil live（需 :50051）
```

剧本目录：`benchmarks/robot/automock/sim_hil_missions/`  
编排器：`benchmarks/robot/automock/sim_hil.py`

---

## 3. 与 Agent harness / fixture 的关系

- **fixture suites**：批量记忆能力回归  
- **agent_scenarios**：记/不记、何时召回的控制面  
- **sim_hil_missions**：把具身状态 + Session + Agent **串成一条模拟联调时间线**

三者同属 automock 平台，Sim HIL 更接近「真机联调」验收形态。
