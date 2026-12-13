# 实验室 Self-Hosted Runner（Nightly LIVE）

**文档编号：** NM-ROBOT-LAB-RUNNER-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [21 量产](./21-Production-Readiness.md)、[26 OPC](./26-OPC-Eval-Autopilot.md)、[29 ROS2](./29-ROS2-NeuroMem-Bridge.md)

---

## 1. 为什么需要自托管

GitHub-hosted runner **没有** `neuromem_server` / 真机端口，只能跑 offline。  
量产 live 证据需要实验室机器：

```bash
./scripts/run_robot_nightly_live.sh   # 强制 live + OPC all + ROS mock
```

CI 开关：仓库变量 `ROBOT_NIGHTLY_LIVE=1`，runner labels：`self-hosted,neuromem`。

---

## 2. 一键准备

```bash
# 软件侧总门禁（推荐先跑；产出 LAB_READY.md）
./scripts/run_robot_lab_gate.sh

# 或逐步准备
./scripts/lab_prepare_self_hosted.sh

# ROS 工作空间布局（默认仓库内 .neuromem_ws；真机可改）
./scripts/setup_neuromem_ros_ws.sh
# NEUROMEM_ROS_WS=$HOME/neuromem_ws ./scripts/setup_neuromem_ros_ws.sh
```

`lab_gate` 覆盖：precommit + OPC offline + ROS mock + itsme 厂商插件 + 资产契约。  
有 :50051 时额外跑 live。

---

## 3. 注册 Runner（人工）

1. GitHub → Settings → Actions → Runners → New self-hosted runner  
2. 按提示安装；**Labels** 填：`self-hosted`、`neuromem`  
3. Settings → Secrets and variables → Actions → Variables：  
   `ROBOT_NIGHTLY_LIVE` = `1`  
4. 确认 `./build/neuromem_server` 可执行（或常驻 :50051）  
5. 验证：`./scripts/run_robot_nightly_live.sh` 退出 0  

产物：`benchmarks/benchmark_results/robot/nightly_live/LATEST/`

---

## 4. itsme 厂商后端

```bash
export NEUROMEM_ITSME_BACKEND=module:itsme_plugins.example_vendor_sdk:create_backend
# 本机 C ABI：
#   ./scripts/build_itsme_native_dylib.sh
#   export NEUROMEM_ITSME_BACKEND=module:itsme_plugins.native_ctypes:create_backend
# 生产改为：module:your_company.itsme_plugin:create_backend
```

示例：`benchmarks/robot/itsme_plugins/example_vendor_sdk.py`  
原生 ctypes：`benchmarks/robot/itsme_plugins/native_ctypes.py`  

先看本机缺口：

```bash
./scripts/run_robot_lab_env_probe.sh
```

开源评测集（勿提交原图）：见 [31](./31-Open-Datasets-Survey.md)。推荐先备 **DigiFace-1M 子集** 或 **LFW**，再：

```bash
export FACEID_DATASET_ROOT=/data/face/lfw
./scripts/run_robot_faceid_dataset_probe.sh
```  
只返回 opaque `person_id` / 姓名；禁止 embedding。

---

## 5. colcon 进整机工作空间

```bash
./scripts/setup_neuromem_ros_ws.sh
# 真机自定义路径：
# NEUROMEM_ROS_WS=$HOME/neuromem_ws ./scripts/setup_neuromem_ros_ws.sh

cd "${NEUROMEM_ROS_WS:-$PWD/.neuromem_ws}"
# 若已安装 colcon，上一脚本会自动 build；否则手动：
# colcon build --packages-select neuromem_robot_bridge
source install/setup.bash   # after colcon build
ros2 run neuromem_robot_bridge bridge_node -- --endpoint 127.0.0.1:50051
ros2 launch neuromem_robot_bridge bridge.launch.py endpoint:=127.0.0.1:50051
```

无 ROS 环境时继续用：

```bash
./scripts/run_robot_ros_bridge_mock.sh
```

---

## 6. 日常节奏（实验室）

| 何时 | 命令 |
|------|------|
| 改代码后 | `./scripts/run_robot_precommit_gate.sh` |
| 每晚 | Actions schedule 或 cron → `run_robot_nightly_live.sh` |
| 发版 | `./scripts/run_robot_release_gate.sh --live` |
| 看结果 | Eval Platform `:8100` → 证据 / Nightly LIVE |

*维护：runner label 或变量名变更时同步 workflow 与本文 §1/§3。*
