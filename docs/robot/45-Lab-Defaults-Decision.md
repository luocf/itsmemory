# 实验室剩余项：含义与已选定最优方案

**文档编号：** NM-ROBOT-LABDEF-20261213  
**机器可读：** `benchmarks/robot/datasets/lab_defaults.json`  
**打印：** `PYTHONPATH=benchmarks/robot/automock python3 -m lab_defaults --write`

---

## 1. 五项分别指什么

| 名称 | 指什么 | 谁做 | 证明什么 |
|------|--------|------|----------|
| **真机 self-hosted L5** | 实验室电脑注册 GitHub Actions **自托管 Runner**（labels: `self-hosted,neuromem`），设 `ROBOT_NIGHTLY_LIVE=1`，每晚跑真 `run_robot_nightly_live.sh`（含本机 `:50051` live） | 人（账号/机器） | 记忆系统在**常驻真服务**上的有效性（EFFECTIVENESS 的 L5） |
| **许可人脸集** | 按官网许可**下载** DigiFace/LFW/OULU/RFW 等到本地目录（**不进 git**），供 itsme 侧精度回归；NeuroMem 仍只收 opaque `face_id` | 人下载；脚本探测 | Face/活体/公平**精度**，不是「记得住」本身 |
| **厂商 SDK** | 用厂商/自研 itsme 插件替换 `example_vendor_sdk`，经 `NEUROMEM_ITSME_BACKEND` 加载 | 厂商交付或自研 | 真识别/活体链路，仍禁止 embedding 入内核 |
| **真 colcon** | 在装了 ROS2 的机器人 PC 上 `colcon build` 编译 `neuromem_robot_bridge`，让话题→gRPC 进整机 | 真机 ROS 环境 | 具身中间件真实联调（非 CI mock） |
| **DROP 列** | 从 SQLite 物理删除遗留列 `trip_chain_id`，只留 `session_id` | 专项迁移（高风险） | 存储层命名纯度；**不增加**召回分数 |

---

## 2. 已自动选定的最优方案（后四项）

### 2.1 许可人脸集 → **隐私优先栈**

| 优先级 | 选定 | 理由 |
|--------|------|------|
| 主识别 | **DigiFace-1M 子集** | 合成脸、合规风险最低；文档 31 已标 P0 首选 |
| 辅协议 | **LFW** | 小、有 `pairs.txt`，作 1:1 基线 |
| 活体 | **OULU-NPU**（备选 CelebA-Spoof） | 协议折清晰，对齐 `liveness_protocol.json` |
| 公平性 | **RFW** | 与现有 protocol_sample cohort 一致 |
| **禁止** | MS-Celeb-1M、未授权爬取 | 合规 |

目录名与 dry-run 夹具一致：`FACEID_DATASETS_ROOT/{digiface1m,lfw,oulu_npu,rfw}`。

### 2.2 厂商 SDK → **native_ctypes 默认，example 仅 CI**

```bash
# 推荐默认（本仓库已可跑）
export NEUROMEM_ITSME_BACKEND=module:itsme_plugins.native_ctypes:create_backend

# CI / 无 dylib 时回退
export NEUROMEM_ITSME_BACKEND=module:itsme_plugins.example_vendor_sdk:create_backend

# 厂商交付后再切
# export NEUROMEM_ITSME_BACKEND=module:<vendor>.itsme_plugin:create_backend
```

**原因：** `native_ctypes` 已强制剥离 biometrics → opaque 卡；等厂商 ABI 再换，避免过早绑死未交付 SDK。

### 2.3 真 colcon → **只编 bridge 包**

```bash
./scripts/setup_neuromem_ros_ws.sh
colcon build --packages-select neuromem_robot_bridge
source install/setup.bash
```

**原因：** 记忆内核留在 `neuromem_server`；ROS 只做话题桥，面最小、与 CI mock 同构。

### 2.4 DROP 列 → **现在不 DROP（双写保持）**

| 决策 | `execute_drop_now: false` |
|------|---------------------------|
| 策略 | `defer_drop_keep_dual_write` |
| 原因 | 对外已只用 `session_id`；双写审计已绿；SQLite DROP 要表重建，收益低、回滚成本高 |
| 何时再开 | 至少一个软件 RC 标签周期无回滚需求后，另立迁移 Round |

---

## 3. Self-hosted L5 → **公司政策不做（非记忆能力缺口）**

| 决策 | `execute_now: false` / `out_of_scope_corporate_policy` |
|------|--------------------------------------------------------|
| 原因 | 公司电脑不允许装 GitHub 自托管 Runner |
| 证据替代 | `run_robot_live_smoke.sh`、`run_robot_full_auto_test.sh` |
| 工程重心 | **NeuroMem 编码 / 召回 / 控记 / 隔离 / 巩固**，不继续堆 Runner 基建 |

可选说明见 [30](./30-Lab-Self-Hosted-Runner.md)；**不阻塞**软件记忆能力交付。

---

## 4. 部署路径：Mac 自测 → Orin（已定）

| 阶段 | 平台 | 做什么 |
|------|------|--------|
| **现在** | macOS | 调试功能 + `./scripts/run_robot_mac_selftest.sh` 自动化测试/评测 |
| **之后** | NVIDIA Orin | Mac 软件门禁绿后再做 aarch64 移植与整机联调 |

详见 [53-Mac-to-Orin-Migration](./53-Mac-to-Orin-Migration.md)。Orin **现在不执行**（`deployment_path.orin.execute_now=false`）。

---

*维护：改默认策略先改 `lab_defaults.json`，再改本文与探测脚本。*
