# 端到端测试规划（Mac 先行）

本文档把「放大数据集 → 看板观察 → 端到端验收」串成一条可执行链路，与 [14-Benchmark-Testing-Guide.md](./14-Benchmark-Testing-Guide.md)、[ARCHITECTURE_SOURCE_OF_TRUTH.md](./ARCHITECTURE_SOURCE_OF_TRUTH.md)、[16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md) 对齐。

> ### 本分支现行 E2E
>
> `feature/robot-memstone` 请以机器人工厂为准，不再以座舱/路采四套为验收：
>
> - [robot/25-Automock-Platform-User-Guide.md](./robot/25-Automock-Platform-User-Guide.md)  
> - [robot/44-Full-Auto-Test.md](./robot/44-Full-Auto-Test.md)  
> - [robot/41-Memory-Effectiveness.md](./robot/41-Memory-Effectiveness.md)  
> - `./scripts/run_robot_full_auto_test.sh` / `run_automock.py --offline-only`
>
> 下文保留为历史 Mac 看板链路说明。

---

## 1. 范围定义（E2E 边界）

| 层级 | 包含 | 不包含（另立项） |
|------|------|------------------|
| 构建 | CMake 编译 `neuromem_server` | 车机 SoC 交叉编译与签章 |
| 服务 | gRPC `localhost:50051` 健康、读写记忆主路径 | OEM 座舱中间件联调 |
| 数据 | `data/benchmarks/` 四套 JSON + `scaled/` 扩量集 | 真实路采全量数据 |
| 验证 | 四套基准 + `benchmark_summary.json` + 可选看板流式 | 正式 ISO 审计包 |

---

## 2. 阶段 A：数据准备（小集 + 大集）

**A1 — 基线小集（回归 / CI）**

若本地尚无 `data/benchmarks/*.json`（该目录常被 `.gitignore` 忽略，需本地生成）：

```bash
python3 data/benchmarks/convert_datasets.py --generate-test-data --output-dir data/benchmarks/
```

**A2 — 扩量集（覆盖 / 压力前的规模试跑）**

```bash
python3 benchmarks/generate_scaled_datasets.py --out data/benchmarks/scaled
```

可调参数见 `python3 benchmarks/generate_scaled_datasets.py --help`（如 `--locomo-extra-turns`）。

**产出约定**

- 小集路径：`data/benchmarks/`
- 大集路径：`data/benchmarks/scaled/`
- 报告里写清 **Dataset 目录 + 生成命令**、**架构文档阶段**（见 [ARCHITECTURE_SOURCE_OF_TRUTH.md](./ARCHITECTURE_SOURCE_OF_TRUTH.md) 强制字段；融合实现进度见 [16 号文档 §7](./16-Memory-OS-Fusion-Architecture.md#第七章-实现分期代码阶段-gates)）。

---

## 3. 阶段 B：服务 + 看板 + 基准（可观察 E2E）

**B1 — 启动 NeuroMem 服务**

```bash
# 示例：按你本机 build 路径调整
cmake --build build --target neuromem_server
./build/neuromem_server   # 默认监听 50051
```

**B2 — 启动看板（先开浏览器再跑基准，才能看到完整流式事件）**

```bash
cd benchmarks
python3 dashboard_server.py --host 127.0.0.1 --port 8000
# 浏览器打开 http://127.0.0.1:8000/
```

**B3 — 跑基准（服务端原生，禁止 fallback）**

小集：

```bash
cd benchmarks
python3 run_benchmarks.py --suite all --data-dir ../data/benchmarks --disable-fallback --stream-to-dashboard
```

大集：

```bash
python3 run_benchmarks.py --suite all --data-dir ../data/benchmarks/scaled --disable-fallback --stream-to-dashboard
```

**B4 — 看板预期现象（验收点）**

- 各套件 **progress** 条与 **suite_complete** 后分数卡片更新  
- LongMemEval / HaluMem **retrieval** 区有条目滚动（若有明细）  
- 结束后 **summary** 区块（若 runner 推送 summary）

**B5 — 产物**

- `benchmarks/benchmark_results/*_result.json`
- `benchmarks/benchmark_results/benchmark_summary.json`

---

## 4. 阶段 C：端到端门禁（建议作为「发布前」固定脚本）

可将下列检查写进 CI 或 nightly（命令按仓库脚本实际调整）：

| 门禁项 | 通过条件 |
|--------|----------|
| 服务存活 | `get_system_status().healthy == True` |
| 基准阈值 | `benchmark_summary.json` 中 `all_targets_met == true`（小集必过；大集可单独设阈值或仅记录回归） |
| 可复现 | 日志/报告中含 Commit、数据目录、`--disable-fallback` |
| 稳定性（可选） | 连续 7 天小集全绿 — 见 [WORLD_CLASS_STEP_BY_STEP.md](./WORLD_CLASS_STEP_BY_STEP.md) |

一键编译+跑分（若存在）：

```bash
./scripts/build_and_benchmark.sh
```

---

## 5. 与「量产验证」的衔接

- **Mac 上 E2E**：证明「构建 → 服务 → gRPC → 记忆链路 → 基准」闭环。  
- **量产**：需叠加目标硬件、真实训练/模型、车规与安全证据；本 E2E 文档不替代 [baseline/MODEL_TRAINING_STATUS.md](./baseline/MODEL_TRAINING_STATUS.md) 中的生产项。

---

## 6. 一页检查表（执行时勾选）

- [ ] 已生成 `data/benchmarks/` 小集  
- [ ] 已生成 `data/benchmarks/scaled/` 大集  
- [ ] `neuromem_server` 监听 50051 且健康  
- [ ] 看板已打开 **再** 运行 `--stream-to-dashboard`  
- [ ] 小集 `all_targets_met`  
- [ ] 大集结果已存档并记录命令与 commit  
- [ ] （可选）nightly / 7 天趋势与归档脚本已接入  

---

*维护：与基准脚本、数据集生成方式变更时同步更新本节命令。*
