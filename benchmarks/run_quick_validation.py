#!/usr/bin/env python3
"""
Quick validation script for academic benchmark datasets.

This script validates the structure and content of academic datasets
without running the full benchmark execution (which can be time-consuming).
"""

import json
import os
import sys

def validate_dataset(dataset_path: str) -> dict:
    """Validate a dataset file and return summary."""
    if not os.path.exists(dataset_path):
        return {"error": f"File not found: {dataset_path}"}
    
    try:
        with open(dataset_path, 'r', encoding='utf-8') as f:
            data = json.load(f)
        
        metadata = data.get('metadata', {})
        size = os.path.getsize(dataset_path)
        
        validation = {
            "file": dataset_path,
            "size_bytes": size,
            "size_mb": round(size / (1024 * 1024), 2),
            "metadata": metadata,
            "structure": {}
        }
        
        # Validate structure based on dataset type
        if 'conversations' in data:
            convs = data['conversations']
            validation['structure']['conversations'] = len(convs)
            if convs:
                validation['structure']['total_turns'] = sum(len(c.get('turns', [])) for c in convs)
        
        if 'knowledge_base' in data:
            validation['structure']['knowledge_entries'] = len(data['knowledge_base'])
        
        if 'real_facts' in data:
            validation['structure']['real_facts'] = len(data['real_facts'])
        
        if 'hallucination_tests' in data:
            validation['structure']['hallucination_tests'] = len(data['hallucination_tests'])
        
        if 'profiles' in data:
            validation['structure']['profiles'] = len(data['profiles'])
        
        if 'scenarios' in data:
            validation['structure']['scenarios'] = len(data['scenarios'])
        
        validation['status'] = "valid"
        return validation
        
    except json.JSONDecodeError as e:
        return {"error": f"Invalid JSON: {e}"}
    except Exception as e:
        return {"error": f"Validation error: {e}"}

def main():
    """Main validation function."""
    data_dir = "../data/benchmarks"
    
    datasets = {
        "LoCoMo Advanced": "locomo_advanced_full.json",
        "LoCoMo Academic": "locomo_academic_full.json",
        "HaluMem Academic": "halumem_academic_full.json",
        "LongMemEval Academic": "longmemeval_academic_full.json",
        "PersonaMem Academic": "personamem_academic_full.json"
    }
    
    print("=" * 80)
    print("📊 学术论文数据集快速验证")
    print("=" * 80)
    print()
    
    all_valid = True
    for name, filename in datasets.items():
        path = os.path.join(data_dir, filename)
        result = validate_dataset(path)
        
        print(f"{'✓' if result.get('status') == 'valid' else '✗'} {name}")
        print(f"  文件: {filename}")
        
        if 'error' in result:
            print(f"  错误: {result['error']}")
            all_valid = False
        else:
            print(f"  大小: {result['size_mb']:.2f} MB")
            print(f"  状态: {result['status']}")
            
            # Print structure details
            if result['structure']:
                print(f"  结构:")
                for key, value in result['structure'].items():
                    print(f"    - {key}: {value:,}")
            
            # Print metadata highlights
            if result['metadata']:
                print(f"  元数据:")
                for key, value in result['metadata'].items():
                    if key not in ['name', 'description', 'version', 'source']:
                        print(f"    - {key}: {value}")
        print()
    
    print("=" * 80)
    if all_valid:
        print("✅ 所有数据集验证通过！")
        print()
        print("📝 运行完整基准测试的命令:")
        print("  cd benchmarks")
        print("  python3 run_enhanced_benchmarks.py --endpoint localhost:50051 --suite all --data-dir ../data/benchmarks --output-dir ./benchmark_results")
        print()
        print("⚠️  注意: 完整运行可能需要较长时间（特别是 LoCoMo Advanced 数据集包含 24,000 回合）")
    else:
        print("❌ 部分数据集验证失败")
    print("=" * 80)
    
    return 0 if all_valid else 1

if __name__ == "__main__":
    sys.exit(main())
