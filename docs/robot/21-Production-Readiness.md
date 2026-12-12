# Robot MemStone 量产就绪清单

**分支：** `feature/robot-memstone`  
**关联：** [20-Robot-Only-Architecture](./20-Robot-Only-Architecture.md)、[17-Robot-MemStone-Plan](./17-Robot-MemStone-Plan.md)

---

## 1. 发布门禁（必须绿）

```bash
./scripts/run_robot_release_gate.sh
```

覆盖：

1. offline automock（契约 + lint + 门禁阈值）
2. C++ 单测：`test_platform_adapter` / `test_rco_platform_enrich` / `test_embodiment_service`
3. 生产配置存在性：`config/neuromem_robot_prod.conf`
4. 关键脚本：`robot_state_publisher.py`、`robot_grpc_state_bridge.py`

可选（服务在线）：

```bash
./scripts/run_robot_release_gate.sh --live
```

---

## 2. 生产启动

```bash
# 数据目录需可写
sudo mkdir -p /var/lib/neuromem/robot/{indexes,audit,encrypted,keys}
sudo chown -R "$(whoami)" /var/lib/neuromem/robot

./build/neuromem_server -c config/neuromem_robot_prod.conf -a robot
```

就绪判定：`GetSystemStatus.ready == true`（healthy + robot 域已绑定 PlatformAdapter）。

具身注入（推荐 gRPC）：

```bash
python3 scripts/robot_grpc_state_bridge.py \
  --place home_kitchen --battery 80 --mode assisting \
  --start-session --session-id mission_prod_001
```

---

## 3. 量产能力边界

| 能力 | 状态 |
|------|------|
| RCO `robot-0.1` + Session API | ✅ |
| 多租户 home/robot/role + guest TTL | ✅（prod TTL=72h） |
| 合规审计 / 导出 | ✅ |
| 具身状态注入（文件热加载 / gRPC） | ✅ |
| `session_id` 存储双写 | ✅（物理 DROP 仍可选） |
| 真机 ROS 节点 | 可选封装 bridge |
| 稠密 3D 场景图 | 非目标 |

---

## 4. 运维注意

- 开发配置 `neuromem_robot.conf` 的 `guest_ttl_hours=0` **不可**直接上量产。
- 定期跑 `scripts/run_robot_nightly.sh`；CI 已挂 offline + C++ smoke。
- 健康恶化时看 `GetDiagnostics` 与 `data/*/audit` 生命周期日志。
