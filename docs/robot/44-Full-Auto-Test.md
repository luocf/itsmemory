# 全量自动化测试（唯一入口）

**文档编号：** NM-ROBOT-FULLAUTO-20261213  
**关联：** [43 CI](./43-CI-and-RC-Hardening.md) · [41 Effectiveness](./41-Memory-Effectiveness.md) · [22 Evidence](./22-Evidence-and-Acceptance.md)

> **一条命令跑完所有可软件自动化的门禁。**  
> 任一步 required 失败 → 非 0 退出；产物 `FULL_AUTO_TEST.md` + JUnit。

---

## 1. 一键

```bash
./scripts/run_robot_full_auto_test.sh
```

有 `build/neuromem_server` 或 `:50051` 时**自动**跑 Live Smoke（硬失败）。  
无服务端时：

```bash
./scripts/run_robot_full_auto_test.sh --skip-live
```

提交前快速档（仍含 automock / lab-path / FaceID / 契约地板）：

```bash
./scripts/run_robot_full_auto_test.sh --fast --skip-live
```

评测台：`:8100` → **Full Auto**。

---

## 2. 覆盖步骤

| 步骤 | 内容 |
|------|------|
| automock offline | 契约 / Agent×11 / HIL / lab_path 等 |
| FaceID pipeline / inventory / protocol | opaque + 布局夹具路径 |
| lab_path dry-run | DigiFace/LFW/OULU/RFW 布局 |
| ROS mock / OPC offline | 桥接与评测自愈 |
| nightly_live DRY_RUN | L5 前置 |
| trip_chain audit | 双写审计 |
| C++ smoke | 有二进制则跑 |
| Live Smoke | 有 server 则强制 |
| Effectiveness | L1–L4 一页 |
| contracts floor | 关键契约键再确认 |

**不包含（需人工实验室）：** self-hosted 真 live、许可真人脸集、厂商 SDK、真 colcon。

---

## 3. CI / 钩子

- GitHub Actions 主作业调用本脚本（`--skip-live` 于 ubuntu；self-hosted 可去该旗标）  
- `./scripts/install_robot_git_hooks.sh` 后，pre-commit 跑 `--fast --skip-live`  

*维护：新增门禁步骤只改 `full_auto_test.py` 的 `run_suite`。*
