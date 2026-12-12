# Robot MemStone 量产就绪清单

**文档编号：** NM-ROBOT-PROD-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [20-Robot-Only-Architecture](./20-Robot-Only-Architecture.md)、[22-Evidence-and-Acceptance](./22-Evidence-and-Acceptance.md)

> **口径：** 下文“可量产”指 **软件交付就绪**（配置、门禁、证据可复核）。整机硬件认证 / 产线烧录另立项目证据。

---

## 1. 发布门禁（必须绿，且归档证据）

```bash
./scripts/run_robot_release_gate.sh
# 可选 live（需 :50051）
./scripts/run_robot_release_gate.sh --live
```

成功后固定产出：

- `benchmarks/benchmark_results/robot/evidence/<UTC-stamp>/EVIDENCE_MANIFEST.json`
- 同目录：`automock_report.json`、`junit.xml`、`release_gate.log`、`ACCEPTANCE.md`
- 快捷入口：`benchmarks/benchmark_results/robot/evidence/LATEST/`
- Round 归档：`benchmarks/benchmark_results/robot/rounds/round_10/`

**复核：** 打开 `EVIDENCE_MANIFEST.json`，核对 `git_sha`、`gate.passed`、`automock.contract_checks`。

门禁覆盖：

1. offline automock（契约 + lint + `gates.yaml` 阈值）
2. C++：`test_platform_adapter` / `test_rco_platform_enrich` / `test_embodiment_service`
3. 生产资产：`neuromem_robot_prod.conf`、bridge 脚本、本文档与证据文档

需求×证据对照总表见 [22-Evidence-and-Acceptance](./22-Evidence-and-Acceptance.md)。

---

## 2. 生产启动

```bash
# 本机软件就绪（无需 GitHub Runner）
./scripts/run_robot_software_ready.sh
# 实验室总门禁
./scripts/run_robot_lab_gate.sh
# 发版证据
./scripts/run_robot_release_gate.sh

sudo mkdir -p /var/lib/neuromem/robot/{indexes,audit,encrypted,keys}
sudo chown -R "$(whoami)" /var/lib/neuromem/robot

./build/neuromem_server -c config/neuromem_robot_prod.conf -a robot
```

就绪判定（有据）：

- gRPC `GetSystemStatus.ready == true`
- 条件：`healthy` 且 robot 域已 `platform_adapter_bound`
- 单测依据：`test/unit/embodiment_service_test.cpp`

具身注入：

```bash
python3 scripts/robot_grpc_state_bridge.py \
  --place home_kitchen --battery 80 --mode assisting \
  --start-session --session-id mission_prod_001
```

---

## 3. 量产能力边界（状态必须能举证）

| 能力 | 状态 | 主要依据 |
|------|------|----------|
| RCO `robot-0.1` + Session API | ✅ | automock `schema_robot_0_1` / `session_id_present` |
| 多租户 + guest TTL | ✅ prod 72h | `prod_guest_ttl_72`；`tenant_*` |
| 合规审计 / 导出 | ✅ | audit lifecycle；导出含 `session_id` |
| 具身注入（文件 / gRPC） | ✅ | Round7–9 单测 + `grpc_*` 契约 |
| `session_id` 存储双写 | ✅ | store 迁移代码 + 视图 |
| 真机 ROS 节点 | ✅ 骨架 | `integrations/ros2/neuromem_robot_bridge` + 文档 29；CI mock |
| 稠密 3D 场景图 | 非目标 | 见 20 文档非目标 |

---

## 4. 运维注意

- `neuromem_robot.conf`（`guest_ttl_hours=0`）仅开发/评测，**禁止**当量产配置。
- 发版前跑 release gate；日常/CI：offline + C++ smoke；可选 nightly live。
- 异常：`GetDiagnostics` + `data_dir/audit`。
