# 进程内记忆能力门禁（Round40）

**文档编号：** NM-ROBOT-MEMCAP-INPROC-20261213  
**动机：** Cursor / CI 沙箱常拦截 `127.0.0.1:50051` gRPC；软件 RC 仍需对 Agent 14–17 能力做端到端断言。

---

## 1. 做法

| 层 | 入口 | 覆盖 |
|----|------|------|
| 进程内 | `test_robot_memory_capability_service` | 空间多跳 / 技能提示 / Mission 后存活 / SUPERSEDES 最新胜出 |
| 一键 | `./scripts/run_robot_memory_capability_verify.sh` | 构建 + 跑进程内；live 仅 best-effort |
| Live（可选） | `./scripts/run_robot_agent_live_15_17.sh` | 真 gRPC 对话 Agent（本机终端） |

进程内直接调用 `NeuroMemService::processContext` / `retrieveMemory` / `onSessionStart|End`，**不经 gRPC**。

环境变量：`NEUROMEM_SKIP_LIVE=1` 跳过 live；`NEUROMEM_FORCE_LIVE=1` 强制尝试（沙箱外）。

## 2. 与 live 的关系

- **软件门禁 = 进程内 PASS**（脚本以进程内为准；live 失败只 WARN）
- Live PASS 是加分项；本机终端已有 `AGENT_LIVE_15_17.md`（2026-12-13）三场景全绿
- Self-hosted GHA runner 仍 `out_of_scope`（公司策略），不阻塞记忆能力闭环

## 3. 命令

```bash
cmake --build build --target test_robot_memory_capability_service -j
./build/test/test_robot_memory_capability_service
./scripts/run_robot_memory_capability_verify.sh
```

---

*维护：改 Agent 14–17 期望时同步本测例与 live 场景 JSON。*
