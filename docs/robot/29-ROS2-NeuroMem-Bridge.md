# ROS 2 ↔ NeuroMem 具身桥（真机封装）

**文档编号：** NM-ROBOT-ROS2-BRIDGE-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [形态 56 · 具身](./56-Form-Factors-Service-Quadruped-Embodied.md#c-具身机器人-embodied) · [21 量产就绪](./21-Production-Readiness.md) · [24 Sim HIL](./24-Sim-HIL-Integration.md)

> 适用于轮式服务机、四足机器狗等凡经 ROS 上报 `place_id` / 电量 / mode 的本体；**不**在桥内实现步态或导航规划。

---

## 1. 目标

把中间件 / 真机 ROS 2 话题映射到已有 gRPC：

`UpdateEmbodimentState` ← `scripts/robot_grpc_state_bridge.py` 同源路径

记忆层仍不驱动 motion / 步态（ADR-R01）。

---

## 2. 布局

| 路径 | 角色 |
|------|------|
| `neuromem_robot_bridge/bridge_node.py` | 节点实现 + mock loop |
| `neuromem_bridge_node.py` | 兼容启动 shim |
| `setup.py` / `package.xml` / `resource/` | ament_python（可 colcon） |
| `launch/bridge.launch.py` | `ros2 launch` 入口 |
| `scripts/run_robot_ros_bridge_mock.sh` | CI mock（无 rclpy） |

默认话题：

| 逻辑 | Topic |
|------|-------|
| place | `/neuromem/place_id` (`std_msgs/String`) |
| battery | `/neuromem/battery_pct` (`Float32`) |
| mode | `/neuromem/mode` (`String`) |
| estop | `/neuromem/emergency_stop` (`Bool`) |
| humans | `/neuromem/human_count` (`Int32`) |

---

## 3. 用法

```bash
# CI / 无 ROS：映射冒烟（默认 dry-run）
./scripts/run_robot_ros_bridge_mock.sh

# 有 neuromem_server：mock 时间线但真实 gRPC
python3 integrations/ros2/neuromem_robot_bridge/neuromem_bridge_node.py --mock-live

# 真机（需 rclpy；colcon 安装后）
ros2 run neuromem_robot_bridge bridge_node -- --endpoint 127.0.0.1:50051 --hz 2
ros2 launch neuromem_robot_bridge bridge.launch.py endpoint:=127.0.0.1:50051
```

colcon 进工作空间见 [30 实验室 Runner](./30-Lab-Self-Hosted-Runner.md) §5。

---

## 4. 验收

- automock 契约：`ros2_bridge_node` / `ros2_bridge_mock_script` / `ros2_bridge_doc`
- `./scripts/run_robot_ros_bridge_mock.sh` 退出 0
- 自托管 nightly live 会顺带跑 mock 冒烟

---

## 5. 非目标

- 不发布 `/cmd_vel` 或任何执行器话题  
- 不在本仓库 vendoring 完整 ROS distro  
- 稠密 SLAM / 点云不进 NeuroMem  

*维护：增话题时同步 TOPIC_MAP、本文 §2 与 mock loop。*
