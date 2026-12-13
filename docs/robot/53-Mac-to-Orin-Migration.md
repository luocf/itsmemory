# Mac 调试自测 → Orin 迁移（部署路径）

**文档编号：** NM-ROBOT-MAC-ORIN-20261213  
**机器可读：** `benchmarks/robot/datasets/lab_defaults.json` → `deployment_path`  
**一键 Mac 自测：** `./scripts/run_robot_mac_selftest.sh`

---

## 1. 总原则

| 阶段 | 平台 | 目标 | 宣称 |
|------|------|------|------|
| **现在** | **macOS 本机** | 功能调试 + 自动化测试 + 评测证据 | 软件 RC / SOFTWARE_EFFECTIVE |
| **之后** | **NVIDIA Orin（机器人机）** | 同源二进制/同 API 上联调；colcon 桥 + 真具身 | 设备 LAB_READY（另立） |

- 记忆能力与契约在 Mac 上**先绿**；Orin 是**移植与整机联调**，不是重新发明记忆内核。  
- Self-hosted GHA runner **仍不做**（公司政策）；Mac 本地门禁替代 L5 证据。  
- Face 原图 / embedding **永不进** NeuroMem / git（Orin 上同样）。

---

## 2. Mac 阶段（当前）

### 2.1 日常调试

```bash
# 服务（robot 适配器）
./build/neuromem_server --config config/neuromem_robot.conf --adapter robot

# 记忆能力进程内门禁（无 gRPC / CI 友好）
./scripts/run_robot_memory_capability_verify.sh

# Agent 切片 / 全量 live（本机 Terminal）
./scripts/run_robot_agent_live_15_17.sh
./scripts/run_robot_agent_live_all.sh
```

### 2.2 自动化自测 + 评测（发版前）

```bash
# 可观察流水线（推荐：逐步 PROGRESS.json + RESULTS + 报告）
./scripts/run_robot_observable_mac_test.sh

# 或简版自测
./scripts/run_robot_mac_selftest.sh
```

产出：
- `benchmarks/benchmark_results/robot/observable_mac_test/LATEST/{PROGRESS,RESULTS,OBSERVABLE_MAC_TEST}.*`
- `benchmarks/benchmark_results/robot/mac_selftest/LATEST/MAC_SELFTEST.md`

建议同时保留：

| 脚本 | 作用 |
|------|------|
| `run_robot_full_auto_test.sh` | 全量软件自动测 |
| `run_robot_effectiveness.sh` | 记忆有效性一页 |
| `run_robot_rc_freeze.sh` | 软件 RC 冻结 |
| `run_robot_release_gate.sh` | 发版证据包 |

---

## 3. Orin 迁移（就绪后再做）

### 3.1 不变契约（Mac 绿什么，Orin 必须同语义）

- RCO `robot-0.1` + `session_id`  
- gRPC：`ProcessContext` / `RetrieveMemory` / Session / Embodiment  
- 租户 `h|r|role|u`；host `r:*` 共享策略  
- Agent 场景 expect（至少 15–17 + supersede）  
- `safety_no_motion`；opaque `face_id` only  

### 3.2 迁移检查清单

| # | 项 | Mac | Orin |
|---|----|-----|------|
| 1 | 构建 | `cmake` darwin arm64/x86 | `linux-aarch64` 本机编或交叉编 |
| 2 | 配置 | `neuromem_robot.conf` | `neuromem_robot_prod.conf` + 设备 `data_dir` |
| 3 | 进程内门禁 | `test_robot_memory_capability_service` | 同测例（可交叉编后跑） |
| 4 | Live Agent | `:50051` 本机 | Orin 上 `:50051` + `run_robot_agent_live_all.sh` |
| 5 | ROS 桥 | CI mock 即可 | `colcon build --packages-select neuromem_robot_bridge` |
| 6 | itsme | native_ctypes / example | 厂商插件（交付后） |
| 7 | 资源 | 开发机 | RAM/存储水位对齐 `resource_limits` |

### 3.3 建议顺序

1. Mac：`run_robot_mac_selftest.sh` + RC Freeze 绿  
2. Orin：装依赖 → 编 `neuromem_server` → `GetSystemStatus.ready`  
3. Orin：跑进程内 memcap + live Agent 子集  
4. Orin：colcon bridge → 话题注入 embodiment  
5. 归档 Orin 证据到 `benchmarks/benchmark_results/robot/orin_bringup/`（目录按需建）

---

## 4. 明确不做（本阶段）

- 未绿 Mac 软件门禁前就上 Orin 堆功能  
- 为 Orin 单独分叉记忆语义  
- 公司电脑装 GHA self-hosted runner  

---

*维护：改部署路径先改 `lab_defaults.json` 的 `deployment_path`，再改本文与 `run_robot_mac_selftest.sh`。*
