# Live 全量 Agent 加压（Round41）

**文档编号：** NM-ROBOT-AGENT-LIVE-ALL-20261213  
**入口：** `./scripts/run_robot_agent_live_all.sh`  
**前置：** `neuromem_server` 监听 `:50051`（`--adapter robot`）

---

## 1. 做什么

对磁盘上全部 `agent_scenarios/*.json`（当前 17 个）做一次 **真 gRPC live** 回归，补齐「进程内门禁 + 切片 live 15–17」之外的全量对话加压。

子集示例：

```bash
AGENT_LIVE_IDS=cross_session_recall_stress,forget_and_decay,supersede_chain \
  ./scripts/run_robot_agent_live_all.sh
```

切片 15–17 仍可用：`./scripts/run_robot_agent_live_15_17.sh`

## 2. 与软件门禁关系

| 门禁 | 依赖 localhost gRPC | 角色 |
|------|---------------------|------|
| `run_robot_memory_capability_verify.sh` | 否（进程内） | 软件 RC / 沙箱默认 |
| Agent offline plan（`dialogue_agent`） | 否 | 全量场景契约 / RPC 规划 |
| `run_robot_agent_live_15_17.sh` | 是 | 融合能力切片 |
| `run_robot_agent_live_all.sh` | 是 | 全量加压证据（请在本机终端跑） |

报告目录：`benchmarks/benchmark_results/robot/agent_live_all/`  
- Offline：`AGENT_OFFLINE_ALL.md`（沙箱可绿）  
- Live：`AGENT_LIVE_ALL.md`（需本机 Terminal，Cursor 沙箱常拦 `127.0.0.1:50051`）

## 3. 启动示例

```bash
./build/neuromem_server --config config/neuromem_robot.conf --adapter robot &
./scripts/run_robot_agent_live_all.sh
```

---

*维护：新增 Agent 场景后无需改脚本（自动扫目录）；改 expect 时以 live 报告为准。*
