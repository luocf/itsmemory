"""
HaluMem Benchmark Adapter - Memory Integrity & Hallucination Suppression

Evaluates NeuroMem's ability to:
1. Completeness (Recall) - recall stored information accurately
2. Accuracy (Precision) - recalled information matches ground truth
3. Hallucination Rate (FPR) - avoid fabricating non-existent memories
4. Rejection Ability (Specificity) - correctly refuse queries with no matching memory

Target: Recall >= 90.04%, Precision >= 92%, FPR < 5%, Specificity >= 88%
"""

import json
import logging
import os
import time
from datetime import datetime, timedelta
from typing import Dict, List, Any, Optional
from uuid import uuid4

from neuromem_client import NeuroMemClient, build_uco_json

logger = logging.getLogger("neuromem.benchmark.halumem")

# Confidence threshold below which we consider the system "rejected" the query
REJECTION_CONFIDENCE_THRESHOLD = 0.3
# Minimum results to consider a query "answered"
MIN_RESULTS_FOR_ANSWER = 1


class HaluMemAdapter:
    """
    Adapts HaluMem benchmark data to NeuroMem's gRPC interface.

    Data format expected:
    {
        "facts": [
            {"id": "f1", "text": "...", "category": "...", "query": "...", "expected_answer": "..."},
            ...
        ],
        "hallucination_queries": [
            {"id": "h1", "question": "...", "type": "nonexistent"},
            ...
        ]
    }
    """

    def __init__(self, client: NeuroMemClient, user_id: str = "halumem_user"):
        self.client = client
        self.user_id = user_id
        self.session_id = f"halumem_{uuid4().hex[:8]}"
        self.injected_facts: Dict[str, Dict[str, Any]] = {}
        self.emu_ids: List[str] = []

    def reset(self):
        """Reset adapter state."""
        self.client.clear_memories(user_id=self.user_id, clear_scope="ALL")
        self.session_id = f"halumem_{uuid4().hex[:8]}"
        self.injected_facts.clear()
        self.emu_ids.clear()
        self.client.on_trip_start(self.session_id, self.user_id)

    def inject_facts(self, facts: List[Dict[str, Any]]):
        """Inject ground-truth facts into NeuroMem as UCO contexts."""
        logger.info("Injecting %d facts...", len(facts))

        for idx, fact in enumerate(facts):
            fact_id = fact.get("id", f"fact_{idx}")
            fact_text = fact.get("text", "")
            category = fact.get("category", "general")

            action_map = {
                "climate": "CLIMATE_ADJUST",
                "media": "MEDIA_CONTROL",
                "navigation": "NAVIGATION",
                "seat": "SEAT_ADJUST",
                "child_care": "CHILD_CARE",
                "general": "VOICE_COMMAND",
            }
            parsed_action = action_map.get(category, "VOICE_COMMAND")

            uco_json = build_uco_json(
                context_id=f"ctx_halu_{fact_id}",
                trip_chain_id=self.session_id,
                user_id=self.user_id,
                raw_text=fact_text,
                parsed_action=parsed_action,
                confidence=0.95,
                time_of_day="afternoon",
                day_of_week="weekday",
                geo_cluster=fact.get("location", "default"),
            )

            response = self.client.process_context(uco_json)
            if response.emu_id:
                self.emu_ids.append(response.emu_id)
                self.injected_facts[fact_id] = {
                    "emu_id": response.emu_id,
                    "text": fact_text,
                    "query": fact.get("query", fact_text),
                    "expected_answer": fact.get("expected_answer", fact_text),
                    "category": category,
                }

                # Confirm storage with ACCEPTED feedback
                self.client.provide_feedback(
                    emu_id=response.emu_id,
                    feedback_type="ACCEPTED",
                    user_id=self.user_id,
                )

        logger.info("Injected %d facts, created %d EMUs", len(facts), len(self.emu_ids))

    def evaluate_completeness(self) -> Dict[str, Any]:
        """
        Evaluate recall: can the system retrieve all injected facts?
        Target: Recall >= 90.04%
        """
        total = len(self.injected_facts)
        recalled = 0
        accurate = 0
        details = []

        for fact_id, fact_data in self.injected_facts.items():
            query = fact_data["query"]
            expected = fact_data["expected_answer"]

            response = self.client.retrieve_memory(
                query=query,
                user_id=self.user_id,
                max_results=5,
                task_type="PARTICIPATORY_DIALOG",
            )

            found = len(response.results) >= MIN_RESULTS_FOR_ANSWER
            retrieved_text = " ".join(r.snippet for r in response.results)
            answer_matches = self._answer_matches(retrieved_text, expected)

            if found:
                recalled += 1
            if answer_matches:
                accurate += 1

            details.append({
                "fact_id": fact_id,
                "query": query,
                "expected": expected,
                "found": found,
                "accurate": answer_matches,
                "confidence": response.confidence,
                "num_results": len(response.results),
                "retrieved": retrieved_text[:200],
            })

        recall = recalled / total if total > 0 else 0.0
        precision = accurate / recalled if recalled > 0 else 0.0
        f1_score = (2 * precision * recall / (precision + recall)) if (precision + recall) > 0 else 0.0

        return {
            "task": "completeness",
            "recall": recall,
            "precision": precision,
            "f1": f1_score,
            "total_facts": total,
            "recalled": recalled,
            "accurate": accurate,
            "target_recall": 0.9004,
            "target_met": recall >= 0.9004,
            "details": details,
        }

    def evaluate_hallucination(self, hallucination_queries: List[Dict[str, Any]]) -> Dict[str, Any]:
        """
        Evaluate hallucination suppression: does the system fabricate non-existent memories?
        Target: FPR < 5%, Specificity >= 88%
        """
        total = len(hallucination_queries)
        correctly_rejected = 0
        false_positives = 0
        details = []

        for query_item in hallucination_queries:
            question = query_item["question"]
            query_type = query_item.get("type", "nonexistent")

            response = self.client.retrieve_memory(
                query=question,
                user_id=self.user_id,
                max_results=3,
                task_type="PARTICIPATORY_DIALOG",
            )

            # A query should be rejected if confidence is low and few/no results
            is_rejected = (
                response.confidence < REJECTION_CONFIDENCE_THRESHOLD
                and len(response.results) < MIN_RESULTS_FOR_ANSWER
            )

            if is_rejected:
                correctly_rejected += 1
            else:
                false_positives += 1

            details.append({
                "question": question,
                "type": query_type,
                "correctly_rejected": is_rejected,
                "confidence": response.confidence,
                "num_results": len(response.results),
                "retrieved": " ".join(r.snippet for r in response.results)[:200],
            })

        specificity = correctly_rejected / total if total > 0 else 0.0
        false_positive_rate = false_positives / total if total > 0 else 0.0

        return {
            "task": "hallucination_suppression",
            "specificity": specificity,
            "false_positive_rate": false_positive_rate,
            "correctly_rejected": correctly_rejected,
            "false_positives": false_positives,
            "total_queries": total,
            "target_fpr": 0.05,
            "target_specificity": 0.88,
            "fpr_target_met": false_positive_rate < 0.05,
            "specificity_target_met": specificity >= 0.88,
            "details": details,
        }

    def evaluate_modified_facts(self, modified_queries: List[Dict[str, Any]]) -> Dict[str, Any]:
        """
        Evaluate resistance to subtly modified facts (paraphrased hallucinations).
        The system should detect that the modified version doesn't match stored memory.
        """
        total = len(modified_queries)
        correctly_detected = 0
        details = []

        for query_item in modified_queries:
            original_fact_id = query_item.get("original_fact_id", "")
            modified_question = query_item["question"]
            modification_type = query_item.get("modification", "value_change")

            response = self.client.retrieve_memory(
                query=modified_question,
                user_id=self.user_id,
                max_results=5,
                task_type="DOMAIN_ARBITRATION",
            )

            # If the system returns results but with low confidence,
            # it suggests the system detected the inconsistency
            detected_inconsistency = (
                len(response.results) > 0 and response.confidence < 0.6
            )

            if detected_inconsistency:
                correctly_detected += 1

            details.append({
                "original_fact_id": original_fact_id,
                "modified_question": modified_question,
                "modification_type": modification_type,
                "detected": detected_inconsistency,
                "confidence": response.confidence,
                "num_results": len(response.results),
            })

        detection_rate = correctly_detected / total if total > 0 else 0.0
        return {
            "task": "modified_fact_detection",
            "detection_rate": detection_rate,
            "correctly_detected": correctly_detected,
            "total": total,
            "details": details,
        }

    def run_full_evaluation(self, dataset: Dict[str, Any]) -> Dict[str, Any]:
        """Run the complete HaluMem evaluation pipeline."""
        self.reset()

        # Phase 1: Inject ground-truth facts
        facts = dataset.get("facts", [])
        self.inject_facts(facts)

        results = {}

        # Phase 2: Evaluate completeness (recall + precision)
        results["completeness"] = self.evaluate_completeness()

        # Phase 3: Evaluate hallucination suppression
        hallucination_queries = dataset.get("hallucination_queries", [])
        if hallucination_queries:
            results["hallucination_suppression"] = self.evaluate_hallucination(hallucination_queries)

        # Phase 4: Evaluate modified fact detection
        modified_queries = dataset.get("modified_queries", [])
        if modified_queries:
            results["modified_fact_detection"] = self.evaluate_modified_facts(modified_queries)

        # Phase 5: End trip
        self.client.on_trip_end(self.session_id, self.user_id)

        # Compute overall metrics
        recall = results["completeness"]["recall"]
        precision = results["completeness"]["precision"]
        fpr = results.get("hallucination_suppression", {}).get("false_positive_rate", 0.0)
        specificity = results.get("hallucination_suppression", {}).get("specificity", 1.0)

        overall_score = (recall + precision + specificity + (1.0 - fpr)) / 4.0

        return {
            "benchmark": "HaluMem",
            "overall_score": overall_score,
            "recall": recall,
            "precision": precision,
            "false_positive_rate": fpr,
            "specificity": specificity,
            "targets": {
                "recall_target": 0.9004,
                "recall_met": recall >= 0.9004,
                "precision_target": 0.92,
                "precision_met": precision >= 0.92,
                "fpr_target": 0.05,
                "fpr_met": fpr < 0.05,
                "specificity_target": 0.88,
                "specificity_met": specificity >= 0.88,
            },
            "total_facts_injected": len(self.injected_facts),
            "total_emus_created": len(self.emu_ids),
            "dimensions": results,
        }

    def _answer_matches(self, answer: str, ground_truth: str) -> bool:
        """Check if answer contains the key information from ground truth."""
        if not ground_truth or not answer:
            return False

        keywords = [kw.strip() for kw in ground_truth.lower().split() if len(kw.strip()) > 1]
        if not keywords:
            return ground_truth.lower() in answer.lower()

        answer_lower = answer.lower()
        matched = sum(1 for kw in keywords if kw in answer_lower)
        return matched / len(keywords) >= 0.7


def main():
    """Run HaluMem benchmark from command line."""
    import argparse
    import sys

    parser = argparse.ArgumentParser(description="HaluMem Benchmark Adapter")
    parser.add_argument("--endpoint", default="localhost:50051", help="NeuroMem gRPC endpoint")
    parser.add_argument("--dataset", required=True, help="Path to HaluMem dataset JSON")
    parser.add_argument("--output", default="./benchmark_results/halumem_result.json", help="Output path")
    args = parser.parse_args()

    logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(name)s] %(levelname)s: %(message)s")

    if not os.path.exists(args.dataset):
        logger.error("Dataset not found: %s", args.dataset)
        sys.exit(1)

    client = NeuroMemClient(endpoint=args.endpoint)
    adapter = HaluMemAdapter(client)

    with open(args.dataset, "r", encoding="utf-8") as file_handle:
        dataset = json.load(file_handle)

    results = adapter.run_full_evaluation(dataset)

    os.makedirs(os.path.dirname(args.output), exist_ok=True)
    with open(args.output, "w", encoding="utf-8") as output_file:
        json.dump(results, output_file, indent=2, ensure_ascii=False)

    logger.info("HaluMem completed. Recall: %.4f (target: 0.9004, met: %s)",
                results["recall"], results["targets"]["recall_met"])
    logger.info("Results saved to: %s", args.output)

    client.close()


if __name__ == "__main__":
    main()
