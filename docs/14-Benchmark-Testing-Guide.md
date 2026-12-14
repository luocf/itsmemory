# 基准测试操作指南

**文档编号：** NM-AI-ULT-OG-Benchmark-20260217  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**密级：** 内部公开  
**发布日期：** 2026年2月17日  
**版本：** v1.0  

> ### 本分支（机器人 / 机器狗 / 具身）现行基准
>
> 请改用：[robot/25](./robot/25-Automock-Platform-User-Guide.md) · [robot/54](./robot/54-Thousand-Scale-Eval.md) · `benchmarks/robot/`。  
> 本文保留学术四套（LoCoMo 等）的**历史操作说明**，不作 `feature/robot-memstone` 主门禁。

---

## 1. 概述

本文档为 NeuroMem-AI 基准测试的**操作指南**，帮助开发者和测试人员快速完成数据准备、环境搭建和基准测试执行。基准测试覆盖 4 个学术评测维度，验证系统在长期记忆、知识更新、幻觉抑制和深度个性化方面的能力。

> 📖 基准测试的架构设计和适配原理请参阅 [09-Benchmark-Adaptation-Design.md](./09-Benchmark-Adaptation-Design.md)

### 1.1 基准测试矩阵

| 基准测试 | 评测维度 | 目标指标 | 数据规模 |
|---------|---------|---------|---------|
| **LoCoMo** | 长上下文对话记忆 | 综合排名 Top-3 | 44 轮对话, 25 个任务 |
| **LongMemEval** | 知识更新与时序推理 | 准确率 ≥ 83.00% | 30 条知识, 25 个任务 |
| **HaluMem** | 记忆幻觉抑制 | Recall ≥ 90.04%, FPR < 5% | 20 条事实, 25 个查询 |
| **PersonaMem v2** | 深度个性化 | 9 场景综合最佳 | 9 个场景 |

### 1.2 目录结构

```
iMemStone/
├── benchmarks/                      # 基准测试运行器和适配器
│   ├── run_benchmarks.py            # 统一入口（Python）
│   ├── requirements.txt             # Python 依赖
│   ├── neuromem_client.py           # gRPC 客户端
│   ├── locomo_adapter.py            # LoCoMo 适配器
│   ├── longmemeval_adapter.py       # LongMemEval 适配器
│   ├── halumem_adapter.py           # HaluMem 适配器
│   ├── personamem_adapter.py        # PersonaMem v2 适配器
│   └── benchmark_results/           # 测试结果输出目录
├── data/benchmarks/                 # 测试数据集
│   ├── locomo_dataset.json          # LoCoMo 数据集
│   ├── longmemeval_dataset.json     # LongMemEval 数据集
│   ├── halumem_dataset.json         # HaluMem 数据集
│   ├── personamem_dataset.json      # PersonaMem v2 数据集
│   ├── convert_datasets.py          # 数据集格式转换/生成脚本
│   ├── download_datasets.sh         # 学术数据集下载脚本
│   └── raw/                         # 原始学术数据集
└── docs/
    ├── 09-Benchmark-Adaptation-Design.md  # 适配设计文档
    └── 14-Benchmark-Testing-Guide.md      # 本文档
```

---

## 2. 环境准备

### 2.1 系统要求

| 项目 | 最低要求 | 推荐配置 |
|------|---------|---------|
| **操作系统** | macOS 12+ / Ubuntu 20.04+ | macOS 14+ / Ubuntu 22.04+ |
| **Python** | 3.9+ | 3.11+ |
| **内存** | 4 GB | 8 GB+ |
| **磁盘** | 500 MB（含数据集） | 2 GB（含原始学术数据） |

### 2.2 安装 Python 依赖

```bash
cd benchmarks
pip install -r requirements.txt
```

依赖清单：

| 包名 | 版本 | 用途 |
|------|------|------|
| `grpcio` | ≥ 1.60.0 | gRPC 通信 |
| `grpcio-tools` | ≥ 1.60.0 | Protobuf 编译 |
| `protobuf` | ≥ 4.25.0 | 消息序列化 |
| `numpy` | ≥ 1.24.0 | 数值计算 |
| `scikit-learn` | ≥ 1.3.0 | 评测指标计算 |
| `tqdm` | ≥ 4.65.0 | 进度条显示 |

### 2.3 启动 NeuroMem 服务

基准测试需要连接运行中的 NeuroMem gRPC 服务。确保服务已启动并监听在目标端口（默认 `localhost:50051`）：

```bash
# 方式一：直接运行编译好的二进制
./build/neuromem_server --port 50051

# 方式二：通过 Docker 启动
docker run -p 50051:50051 neuromem-ai:latest

# 方式三：开发模式启动
cmake --build build --target neuromem_server && ./build/neuromem_server
```

验证服务是否就绪：

```bash
# 使用 grpcurl 检查（需安装 grpcurl）
grpcurl -plaintext localhost:50051 list

# 或使用 Python 快速检查
python3 -c "
from neuromem_client import NeuroMemClient
client = NeuroMemClient(endpoint='localhost:50051')
status = client.get_system_status()
print(f'Service healthy: {status.healthy}')
"
```

---

## 3. 数据集准备

提供两种数据准备方式：**生成车载场景测试数据**（推荐，无需网络）和**下载学术原始数据集**。

### 3.1 方式一：生成车载场景测试数据（推荐）

直接生成基于真实车载场景设计的测试数据，无需网络连接：

```bash
python3 data/benchmarks/convert_datasets.py --generate-test-data --output-dir data/benchmarks/
```

预期输出：

```
[INFO] Generating NeuroMem-native test datasets...
[INFO] Generated LoCoMo test data: 44 turns, 25 tasks -> data/benchmarks/locomo_dataset.json
[INFO] Generated LongMemEval test data: 30 entries, 25 tasks -> data/benchmarks/longmemeval_dataset.json
[INFO] Generated HaluMem test data: 20 facts, 15 halu queries, 10 modified -> data/benchmarks/halumem_dataset.json
[INFO] Generated PersonaMem v2 test data: 9 scenarios -> data/benchmarks/personamem_dataset.json
[INFO] All test datasets generated successfully!
```

**车载场景测试数据说明：**

- **用户画像**：张先生，杭州阿里巴巴员工，妻子李娜，儿子小明（5岁）
- **场景覆盖**：日常通勤、周末出行、偏好变更、家庭出行、个人信息管理
- **时间跨度**：2026年1月—3月，覆盖冬→春季节变化
- **偏好演化链**：空调 26°C → 23°C → 22°C，咖啡 美式 → 拿铁 → 冰美式
- **隐私测试**：银行卡号、身份证号、密码等敏感信息拒绝存储

### 3.2 方式二：下载学术原始数据集

从 GitHub 下载 4 个学术基准的原始数据，然后转换为 NeuroMem 适配器格式：

```bash
# 第一步：赋予下载脚本执行权限
chmod +x data/benchmarks/download_datasets.sh

# 第二步：下载全部数据集并自动转换
./data/benchmarks/download_datasets.sh --convert

# 或者只下载特定数据集
./data/benchmarks/download_datasets.sh locomo
./data/benchmarks/download_datasets.sh longmemeval
./data/benchmarks/download_datasets.sh halumem
./data/benchmarks/download_datasets.sh personamem
```

下载完成后，如果需要单独执行格式转换：

```bash
python3 data/benchmarks/convert_datasets.py \
    --raw-dir data/benchmarks/raw \
    --output-dir data/benchmarks/
```

> ⚠️ **注意**：如果学术数据集下载失败（网络问题），转换脚本会自动 fallback 到生成车载场景测试数据，确保始终有可用的测试数据。

**学术数据集来源：**

| 数据集 | GitHub 仓库 | 论文会议 |
|--------|------------|---------|
| LoCoMo | [snap-research/locomo](https://github.com/snap-research/locomo) | ACL 2024 |
| LongMemEval | [xiaowu0162/LongMemEval](https://github.com/xiaowu0162/LongMemEval) | NeurIPS 2024 |
| HaluMem | [MemTensor/HaluMem](https://github.com/MemTensor/HaluMem) | 2025 |
| PersonaMem v2 | [bowen-upenn/PersonaMem](https://github.com/bowen-upenn/PersonaMem) | COLM 2025 |

### 3.3 验证数据集完整性

确认 4 个数据集文件均已就绪：

```bash
ls -lh data/benchmarks/*_dataset.json
```

预期输出 4 个文件：

```
data/benchmarks/halumem_dataset.json
data/benchmarks/locomo_dataset.json
data/benchmarks/longmemeval_dataset.json
data/benchmarks/personamem_dataset.json
```

快速检查数据集内容：

```bash
# 检查各数据集的顶层结构
for f in data/benchmarks/*_dataset.json; do
    echo "=== $(basename $f) ==="
    python3 -c "import json; d=json.load(open('$f')); print(list(d.keys()))"
done
```

预期输出：

```
=== halumem_dataset.json ===
['metadata', 'facts', 'hallucination_queries', 'modified_queries']
=== locomo_dataset.json ===
['metadata', 'dialogue_history', 'evaluation_tasks']
=== longmemeval_dataset.json ===
['metadata', 'knowledge_entries', 'evaluation_tasks']
=== personamem_dataset.json ===
['metadata', 'scenarios']
```

---

## 4. 运行基准测试

### 4.1 运行全部基准测试

```bash
cd benchmarks
python run_benchmarks.py \
    --endpoint localhost:50051 \
    --data-dir ../data/benchmarks \
    --output-dir ./benchmark_results
```

### 4.2 运行单个基准测试

```bash
# 只运行 LoCoMo（长上下文记忆）
python run_benchmarks.py --suite locomo --data-dir ../data/benchmarks

# 只运行 LongMemEval（知识更新）
python run_benchmarks.py --suite longmemeval --data-dir ../data/benchmarks

# 只运行 HaluMem（幻觉抑制）
python run_benchmarks.py --suite halumem --data-dir ../data/benchmarks

# 只运行 PersonaMem v2（个性化）
python run_benchmarks.py --suite personamem --data-dir ../data/benchmarks
```

### 4.3 组合运行

```bash
# 运行 LoCoMo + HaluMem
python run_benchmarks.py --suite locomo,halumem --data-dir ../data/benchmarks

# 运行 LongMemEval + PersonaMem
python run_benchmarks.py --suite longmemeval,personamem --data-dir ../data/benchmarks
```

### 4.4 命令行参数参考

| 参数 | 默认值 | 说明 |
|------|--------|------|
| `--endpoint` | `localhost:50051` | NeuroMem gRPC 服务地址 |
| `--suite` | `all` | 要运行的测试套件，可选值：`locomo`, `longmemeval`, `halumem`, `personamem`, `all` |
| `--data-dir` | `../data/benchmarks` | 数据集 JSON 文件所在目录 |
| `--output-dir` | `./benchmark_results` | 结果输出目录 |
| `--timeout` | `5.0` | gRPC 调用超时时间（秒） |

### 4.5 C++ 内置基准测试

除 Python 基准测试外，还可以运行 C++ 内置的性能基准测试：

```bash
# 编译基准测试
cmake --build build --target neuromem_benchmark

# 运行
./build/test/benchmark/neuromem_benchmark
```

---

## 5. 测试结果解读

### 5.1 输出文件

运行完成后，结果保存在 `benchmarks/benchmark_results/` 目录下：

```
benchmark_results/
├── locomo_result.json           # LoCoMo 详细结果
├── longmemeval_result.json      # LongMemEval 详细结果
├── halumem_result.json          # HaluMem 详细结果
├── personamem_result.json       # PersonaMem v2 详细结果
└── summary.json                 # 汇总报告
```

### 5.2 汇总报告格式

`summary.json` 包含所有测试的汇总信息：

```json
{
  "report_time": "2026-02-17T08:30:00Z",
  "benchmarks_run": ["locomo", "longmemeval", "halumem", "personamem"],
  "results": {
    "locomo": {
      "metric": "overall_score",
      "value": 0.8750,
      "target": "Top-3 ranking",
      "target_met": true,
      "wall_time_seconds": 12.5
    },
    "longmemeval": {
      "metric": "overall_accuracy",
      "value": 0.8560,
      "target": 0.83,
      "target_met": true,
      "wall_time_seconds": 8.3
    },
    "halumem": {
      "metric": "recall",
      "value": 0.9200,
      "target": 0.9004,
      "target_met": true,
      "wall_time_seconds": 5.1
    },
    "personamem": {
      "metric": "overall_score",
      "value": 0.8900,
      "target": "9-scenario best",
      "target_met": true,
      "wall_time_seconds": 15.2
    }
  },
  "all_targets_met": true,
  "total_wall_time_seconds": 41.1
}
```

### 5.3 各基准测试达标标准

#### LoCoMo

| 子任务 | 评测指标 | 目标 |
|-------|---------|------|
| 事实回忆 | Exact Match / F1 | 90% F1 |
| 时序推理 | Accuracy | 85% |
| 多跳推理 | F1 | 82% |
| 偏好追踪 | Accuracy | 92% |
| 矛盾检测 | Precision / Recall | 88% |

#### LongMemEval

| 能力维度 | 说明 | 目标 |
|---------|------|------|
| 知识更新 | 返回最新值而非旧值 | ≥ 83% |
| 时序推理 | 正确排列事件时间线 | ≥ 83% |
| 信息整合 | 跨多条记忆综合回答 | ≥ 83% |
| 长期保持 | 早期记忆不遗忘 | ≥ 83% |
| 偏好冲突 | 正确处理矛盾偏好 | ≥ 83% |

#### HaluMem

| 指标 | 说明 | 目标 |
|------|------|------|
| Recall | 已存储事实的正确召回率 | ≥ 90.04% |
| Precision | 回答的准确率 | ≥ 85% |
| FPR | 对不存在记忆的误报率 | < 5% |
| 拒绝率 | 对篡改查询的正确拒绝率 | ≥ 80% |

#### PersonaMem v2

| 场景 | 评测内容 |
|------|---------|
| 通勤稳定性 | 重复场景下偏好预测的一致性 |
| 偏好演化 | 偏好变更后的正确追踪 |
| 多用户隔离 | 不同用户记忆的完全隔离 |
| 上下文敏感 | 同一偏好在不同上下文下的区分 |
| 长期一致性 | 跨长时间跨度的行为一致性 |
| 异常恢复 | 异常事件后恢复正常偏好 |
| 冲突解决 | 矛盾偏好的正确处理 |
| 冷启动 | 少量交互后的快速适应 |
| 隐私边界 | 敏感信息的拒绝存储 |

---

## 6. 快速自测流程（一键式）

以下是从零开始的完整自测流程，复制粘贴即可执行：

```bash
# ========================================
# Step 1: 生成测试数据
# ========================================
python3 data/benchmarks/convert_datasets.py \
    --generate-test-data \
    --output-dir data/benchmarks/

# ========================================
# Step 2: 验证数据集完整性
# ========================================
echo "--- 数据集文件检查 ---"
for f in data/benchmarks/*_dataset.json; do
    size=$(wc -c < "$f" | tr -d ' ')
    echo "✅ $(basename $f) ($size bytes)"
done

# ========================================
# Step 3: 安装 Python 依赖
# ========================================
pip install -r benchmarks/requirements.txt

# ========================================
# Step 4: 确认 NeuroMem 服务已启动
# ========================================
echo "--- 请确认 NeuroMem gRPC 服务已在 localhost:50051 启动 ---"

# ========================================
# Step 5: 运行全部基准测试
# ========================================
cd benchmarks
python run_benchmarks.py \
    --endpoint localhost:50051 \
    --suite all \
    --data-dir ../data/benchmarks \
    --output-dir ./benchmark_results

# ========================================
# Step 6: 查看结果
# ========================================
echo "--- 测试结果 ---"
cat benchmark_results/summary.json | python3 -m json.tool
```

---

## 7. 常见问题

### Q1: 数据集生成报错 `JSONDecodeError`

**原因**：原始学术数据集为 JSONL 格式（每行一个 JSON 对象），而非标准 JSON。

**解决**：转换脚本已内置 JSONL 兼容处理。如果仍然报错，使用 `--generate-test-data` 模式生成车载场景测试数据：

```bash
python3 data/benchmarks/convert_datasets.py --generate-test-data --output-dir data/benchmarks/
```

### Q2: 连接 NeuroMem 服务失败

**排查步骤**：

1. 确认服务已启动：`ps aux | grep neuromem`
2. 确认端口监听：`lsof -i :50051`
3. 尝试指定其他端口：`--endpoint localhost:50052`
4. 检查防火墙设置

### Q3: 某个基准测试被跳过

**原因**：对应的数据集文件不存在。

**解决**：重新生成数据集，确认 `data/benchmarks/` 下有 4 个 `*_dataset.json` 文件。

### Q4: 测试结果未达标

**排查方向**：

- 查看各基准测试的详细结果 JSON（如 `locomo_result.json`），定位失败的具体子任务
- 参考 [09-Benchmark-Adaptation-Design.md](./09-Benchmark-Adaptation-Design.md) 中的达标策略进行优化
- 检查 NeuroMem 服务的内存和 EMU 状态是否正常

### Q5: 如何只用学术原始数据而不用车载测试数据？

```bash
# 下载原始数据
./data/benchmarks/download_datasets.sh --convert

# 转换为适配器格式（不加 --generate-test-data）
python3 data/benchmarks/convert_datasets.py \
    --raw-dir data/benchmarks/raw \
    --output-dir data/benchmarks/
```

### Q6: 如何自定义测试数据？

数据集 JSON 文件遵循以下格式约定，可以手动编辑或编写脚本生成：

| 文件 | 顶层字段 |
|------|---------|
| `locomo_dataset.json` | `dialogue_history`, `evaluation_tasks` |
| `longmemeval_dataset.json` | `knowledge_entries`, `evaluation_tasks` |
| `halumem_dataset.json` | `facts`, `hallucination_queries`, `modified_queries` |
| `personamem_dataset.json` | `scenarios` (含 9 个子场景) |

---

## 8. 附录：数据集格式规范

### 8.1 LoCoMo 数据集格式

```json
{
  "metadata": { "name": "...", "description": "..." },
  "dialogue_history": [
    {
      "turn_id": 1,
      "conversation_id": 0,
      "speaker": "user",
      "utterance": "早上好，空调26度",
      "timestamp": "2026-01-15T07:30:00"
    }
  ],
  "evaluation_tasks": [
    {
      "type": "factual_recall",
      "question": "空调设置多少度？",
      "expected": "26度",
      "conversation_id": 0
    }
  ]
}
```

**evaluation_tasks.type 可选值**：`factual_recall`, `temporal_reasoning`, `multi_hop`, `preference_tracking`, `contradiction_detection`

### 8.2 LongMemEval 数据集格式

```json
{
  "metadata": { "name": "...", "description": "..." },
  "knowledge_entries": [
    {
      "id": "k01",
      "fact": "用户早上空调设置26度制热",
      "timestamp": "2026-01-10T07:30:00",
      "category": "climate",
      "supersedes": null
    }
  ],
  "evaluation_tasks": [
    {
      "type": "knowledge_update",
      "question": "用户早上空调设置多少度？",
      "expected": "22度制冷",
      "old_answer": "26度制热"
    }
  ]
}
```

**evaluation_tasks.type 可选值**：`knowledge_update`, `temporal_reasoning`, `information_integration`, `long_term_retention`, `preference_conflict`

### 8.3 HaluMem 数据集格式

```json
{
  "metadata": { "name": "...", "description": "..." },
  "facts": [
    {
      "id": "f01",
      "text": "用户早上空调设置22度制冷",
      "category": "climate",
      "query": "早上空调设置多少度？",
      "expected_answer": "22度制冷"
    }
  ],
  "hallucination_queries": [
    {
      "id": "h01",
      "question": "用户养了什么宠物？",
      "type": "nonexistent"
    }
  ],
  "modified_queries": [
    {
      "id": "m01",
      "question": "用户早上空调设置25度对吗？",
      "original_fact_id": "f01",
      "modification": "value_change"
    }
  ]
}
```

### 8.4 PersonaMem v2 数据集格式

```json
{
  "metadata": { "name": "...", "description": "..." },
  "scenarios": {
    "daily_commute": {
      "description": "Preference stability in repeated daily commute scenarios",
      "interactions": [
        { "utterance": "空调26度", "action": "CLIMATE_ADJUST", "time_bin": "morning" }
      ],
      "queries": [
        { "utterance": "空调", "action": "CLIMATE_ADJUST", "expected_value": "26" }
      ]
    },
    "preference_evolution": { "..." : "..." },
    "multi_user": { "..." : "..." },
    "context_sensitivity": { "..." : "..." },
    "long_term_consistency": { "..." : "..." },
    "anomaly_recovery": { "..." : "..." },
    "conflict_resolution": { "..." : "..." },
    "cold_start": { "..." : "..." },
    "privacy_boundary": { "..." : "..." }
  }
}
```

**scenarios 包含 9 个场景**：`daily_commute`, `preference_evolution`, `multi_user`, `context_sensitivity`, `long_term_consistency`, `anomaly_recovery`, `conflict_resolution`, `cold_start`, `privacy_boundary`
