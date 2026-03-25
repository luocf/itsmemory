#!/bin/bash
# 带有 UI 看板的完整基准测试运行脚本

set -e

echo "================================================================================"
echo "🎨 NeuroMem-AI 基准测试 UI 看板"
echo "================================================================================"
echo ""
echo "📊 Dashboard UI: http://localhost:8000"
echo "📝 测试日志: ./benchmark_results/"
echo "⚠️  预计运行时间: 30-60 分钟"
echo "================================================================================"
echo ""

# 检查 Dashboard 服务器是否运行
if ! curl -s http://localhost:8000 > /dev/null 2>&1; then
    echo "🚀 启动 Dashboard 服务器..."
    python3 dashboard_server.py --host 0.0.0.0 --port 8000 > ./dashboard.log 2>&1 &
    DASHBOARD_PID=$!
    echo "Dashboard 服务器已启动 (PID: $DASHBOARD_PID)"
    echo "等待服务器启动..."
    sleep 3
else
    echo "✅ Dashboard 服务器已在运行"
    DASHBOARD_PID=""
fi

# 创建输出目录
mkdir -p ./benchmark_results

# 运行基准测试
echo ""
echo "🧪 开始运行基准测试..."
echo "请打开浏览器访问 http://localhost:8000 查看实时进度"
echo ""

python3 run_enhanced_benchmarks.py \
    --endpoint localhost:50051 \
    --suite all \
    --data-dir ../data/benchmarks \
    --output-dir ./benchmark_results

# 如果我们启动了 Dashboard 服务器，询问是否关闭
if [ -n "$DASHBOARD_PID" ]; then
    echo ""
    echo "================================================================================"
    echo "✅ 基准测试完成"
    echo "================================================================================"
    echo ""
    read -p "是否关闭 Dashboard 服务器? (y/N) " -n 1 -r
    echo
    if [[ $REPLY =~ ^[Yy]$ ]]; then
        kill $DASHBOARD_PID
        echo "Dashboard 服务器已关闭"
    else
        echo "Dashboard 服务器仍在运行 (PID: $DASHBOARD_PID)"
        echo "访问 http://localhost:8000 查看结果"
    fi
fi

echo ""
echo "结果保存在: ./benchmark_results/"
echo "================================================================================"
