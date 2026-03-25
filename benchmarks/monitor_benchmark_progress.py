#!/usr/bin/env python3
"""
基准测试进度监控脚本

实时监控基准测试的运行进度和日志输出。
"""

import os
import re
import time
from datetime import datetime

def parse_log_file(log_path):
    """解析日志文件提取进度信息"""
    if not os.path.exists(log_path):
        return None
    
    with open(log_path, 'r', encoding='utf-8') as f:
        content = f.read()
    
    # 提取关键信息
    info = {
        'current_benchmark': None,
        'progress': [],
        'errors': [],
        'last_update': None
    }
    
    # 查找当前运行的基准测试
    benchmarks = ['LoCoMo', 'LongMemEval', 'HaluMem', 'PersonaMem']
    for benchmark in benchmarks:
        if f"Running {benchmark}" in content:
            info['current_benchmark'] = benchmark
            break
    
    # 提取进度信息
    progress_patterns = [
        r'Processed (\d+) total turns',
        r'Stored (\d+) knowledge',
        r'Stored (\d+) real facts',
        r'Processed (\d+) profiles',
        r'Tested (\d+) queries',
        r'Conducted (\d+) tests'
    ]
    
    for pattern in progress_patterns:
        matches = re.findall(pattern, content)
        if matches:
            info['progress'].extend(matches)
    
    # 提取错误信息
    error_patterns = [
        r'ERROR:.*',
        r'Error:.*',
        r'Failed:.*'
    ]
    
    for pattern in error_patterns:
        matches = re.findall(pattern, content, re.IGNORECASE)
        if matches:
            info['errors'].extend(matches)
    
    # 获取最后更新时间
    if content:
        info['last_update'] = datetime.fromtimestamp(os.path.getmtime(log_path))
    
    return info

def monitor_benchmark(log_dir='./benchmark_results'):
    """监控基准测试进度"""
    print("=" * 80)
    print("📊 基准测试进度监控")
    print("=" * 80)
    print()
    
    log_files = []
    if os.path.exists(log_dir):
        log_files = [f for f in os.listdir(log_dir) if f.endswith('.log')]
    
    if not log_files:
        print("❌ 未找到日志文件")
        print(f"   请先运行基准测试: ./run_full_benchmark.sh")
        return
    
    # 获取最新的日志文件
    latest_log = max(log_files, key=lambda f: os.path.getmtime(os.path.join(log_dir, f)))
    log_path = os.path.join(log_dir, latest_log)
    
    print(f"📝 监控日志文件: {latest_log}")
    print(f"📅 最后更新: {datetime.fromtimestamp(os.path.getmtime(log_path))}")
    print()
    
    # 解析日志
    info = parse_log_file(log_path)
    
    if info:
        if info['current_benchmark']:
            print(f"🔄 当前运行: {info['current_benchmark']}")
        else:
            print("⏸️  等待测试开始...")
        
        if info['progress']:
            print(f"📈 进度信息:")
            for progress in info['progress'][-5:]:  # 显示最近5条进度
                print(f"   - {progress}")
        
        if info['errors']:
            print(f"⚠️  错误信息:")
            for error in info['errors'][-5:]:  # 显示最近5条错误
                print(f"   - {error}")
        
        print()
        print("💡 提示: 按 Ctrl+C 退出监控，测试会继续在后台运行")
    else:
        print("⏳ 日志文件为空或正在写入中...")
    
    print()
    print("=" * 80)

def main():
    """主函数"""
    import argparse
    
    parser = argparse.ArgumentParser(description="监控基准测试进度")
    parser.add_argument("--log-dir", default="./benchmark_results", 
                        help="日志文件目录 (default: ./benchmark_results)")
    parser.add_argument("--watch", "-w", action="store_true",
                        help="持续监控模式（每5秒更新）")
    
    args = parser.parse_args()
    
    if args.watch:
        try:
            while True:
                os.system('clear' if os.name == 'posix' else 'cls')
                monitor_benchmark(args.log_dir)
                time.sleep(5)
        except KeyboardInterrupt:
            print("\n\n👋 监控已停止")
    else:
        monitor_benchmark(args.log_dir)

if __name__ == "__main__":
    main()
