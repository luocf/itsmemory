#!/bin/bash
# 完整学术论文基准测试运行脚本
# 包含所有数据集：LoCoMo Advanced (24,000回合), LoCoMo Academic (6,000回合), HaluMem Academic, LongMemEval Academic, PersonaMem Academic

set -e

echo "================================================================================"
echo "🚀 开始运行完整的学术论文基准测试"
echo "================================================================================"
echo "开始时间: $(date)"
echo ""
echo "测试数据集:"
echo "  - LoCoMo Advanced: 24,000 回合 (20 对话)"
echo "  - LoCoMo Academic: 6,000 回合 (10 对话)"
echo "  - HaluMem Academic: 50 真实事实 + 50 幻觉测试"
echo "  - LongMemEval Academic: 100 知识条目 + 50 评估任务"
echo "  - PersonaMem Academic: 50 用户画像 + 150 测试用例"
echo ""
echo "⚠️  预计运行时间: 30-60 分钟（取决于网络和服务性能）"
echo "================================================================================"
echo ""

# 创建输出目录
mkdir -p ./benchmark_results

# 记录开始时间
START_TIME=$(date +%s)

# 运行基准测试
python3 run_enhanced_benchmarks.py \
    --endpoint localhost:50051 \
    --suite all \
    --data-dir ../data/benchmarks \
    --output-dir ./benchmark_results \
    2>&1 | tee ./benchmark_results/full_benchmark_$(date +%Y%m%d_%H%M%S).log

# 记录结束时间
END_TIME=$(date +%s)

# 计算运行时间
DURATION=$((END_TIME - START_TIME))
HOURS=$((DURATION / 3600))
MINUTES=$(((DURATION % 3600) / 60))
SECONDS=$((DURATION % 60))

echo ""
echo "================================================================================"
echo "✅ 基准测试完成"
echo "================================================================================"
echo "结束时间: $(date)"
echo "总运行时间: ${HOURS}小时 ${MINUTES}分钟 ${SECONDS}秒"
echo "结果保存在: ./benchmark_results/"
echo "================================================================================"
