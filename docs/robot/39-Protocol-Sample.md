# 活体 / 公平性协议抽样（P3）

**文档编号：** NM-ROBOT-PROTOSAMPLE-20261213  
**关联：** [31 Survey](./31-Open-Datasets-Survey.md) · [33 PRD](./33-Robot-Memory-PRD.md) · [38 Inventory](./38-FaceID-Dataset-Inventory.md)

> 对活体协议做 **分层抽样**（live / spoof·attack），并对 RFW 风格 cohort 做 **公平性 spot-check**。  
> 输出仅含 metadata + opaque `face_id`；**不**把 embedding / 原图写入 NeuroMem。

---

## 1. 一键

```bash
# 可选外置
# export LIVENESS_DATASET_ROOT=/data/face/oulu_npu   # 需 liveness_protocol.json
# export FAIRNESS_DATASET_ROOT=/data/face/rfw        # 需 fairness_protocol.json
# export PROTOCOL_SAMPLE_SEED=lab-nightly-2026

./scripts/run_robot_protocol_sample.sh
cat benchmarks/benchmark_results/robot/protocol_sample/LATEST/PROTOCOL_SAMPLE.md
```

无外置时使用合成 stand-in：`liveness_synthetic` + `fairness_synthetic`（CI / 开发机）。

评测台：`:8100` → **Protocol Sample**。

---

## 2. 验收口径

| 检查 | 期望 |
|------|------|
| 活体抽样 | ≥1 live + ≥1 spoof；尽量覆盖多种 `attack` |
| spoof 策略 | `on_spoof → do_not_bind_face_id`（协议 policy） |
| 公平性 | ≥2 cohort；成对均为 `face_*` opaque id |
| 卫生 | 样本行无 embedding / image_bytes |

---

## 3. 与 Nightly

`run_robot_nightly.sh` 在 FaceID 管线后跑 inventory + protocol sample，归档进 nightly 目录。

*维护：新增 cohort / attack 类型时改 `protocol_sample.py` 与本表。*
