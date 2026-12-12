"""
NeuroMem gRPC Client - shared client for all benchmark adapters.

Wraps the gRPC stub with convenience methods matching the 11 service RPCs
defined in proto/neuromem.proto.
"""

import json
import time
import logging
from dataclasses import dataclass, field
from typing import List, Optional, Dict, Any
from uuid import uuid4
from datetime import datetime

import grpc

logger = logging.getLogger("neuromem.benchmark")


@dataclass
class SuggestedAction:
    action_type: str = ""
    action_value: str = ""
    confidence: float = 0.0
    explanation: str = ""
    source_reference: str = ""
    retrieval_latency_ms: float = 0.0
    context_tokens_used: int = 0


@dataclass
class RetrievalResult:
    memory_id: str = ""
    source_type: str = "EMU"
    score: float = 0.0
    engram_strength: float = 0.0
    snippet: str = ""
    source_reference: str = ""
    confidence: float = 0.0
    explanation: str = ""


@dataclass
class ProcessContextResponse:
    error_code: int = 0
    error_message: str = ""
    emu_id: str = ""
    suggested_action: Optional[SuggestedAction] = None
    processing_time_ms: float = 0.0
    decision_path: str = ""


@dataclass
class RetrieveMemoryResponse:
    error_code: int = 0
    error_message: str = ""
    results: List[RetrievalResult] = field(default_factory=list)
    retrieval_time_ms: float = 0.0
    confidence: float = 0.0
    explanation: str = ""


@dataclass
class FeedbackResponse:
    error_code: int = 0
    error_message: str = ""
    new_strength: float = 0.0
    new_state: str = ""


@dataclass
class MemorySummaryResponse:
    error_code: int = 0
    total_emu_count: int = 0
    total_smk_count: int = 0
    total_skill_count: int = 0
    working_memory_context: str = ""


@dataclass
class SystemStatusResponse:
    healthy: bool = True
    ram_usage_bytes: int = 0
    ram_limit_bytes: int = 0
    cpu_usage_percent: float = 0.0
    total_emu_count: int = 0
    index_healthy: bool = True
    encryption_healthy: bool = True
    ready: bool = False
    domain: str = ""
    platform_adapter_bound: bool = False
    build_version: str = ""


@dataclass
class DiagnosticEntry:
    dtc_code: int = 0
    severity: int = 0
    message: str = ""
    timestamp: str = ""
    resolved: bool = False

@dataclass
class TripEndResponse:
    error_code: int = 0
    error_message: str = ""
    emus_flushed: int = 0
    flush_time_ms: float = 0.0


@dataclass
class TripEndResponse:
    error_code: int = 0
    emus_flushed: int = 0
    flush_time_ms: float = 0.0


def build_uco_json(
    context_id: str,
    trip_chain_id: str,
    user_id: str = "benchmark_user",
    raw_text: str = "",
    parsed_action: str = "VOICE_COMMAND",
    confidence: float = 0.85,
    time_of_day: str = "afternoon",
    day_of_week: str = "weekday",
    geo_cluster: str = "default",
    cabin_temperature_c: float = 24.0,
    passengers: Optional[List[str]] = None,
    driver_mood: str = "neutral",
    stress_level: float = 0.3,
    speed_kmh: int = 40,
    recent_interactions: Optional[List[Dict[str, Any]]] = None,
    timestamp: Optional[datetime] = None,
) -> str:
    """Build a UCO v3.0 JSON string for ProcessContext."""
    effective_timestamp = timestamp if timestamp is not None else datetime.utcnow()
    uco = {
        "schema_version": "3.0",
        "context_id": context_id,
        "timestamp": effective_timestamp.isoformat() + "Z",
        "trip_chain_id": trip_chain_id,
        "user": {
            "user_id": user_id,
            "passengers": passengers or [user_id],
        },
        "intent": {
            "raw_text": raw_text,
            "parsed_action": parsed_action,
            "confidence": confidence,
        },
        "environment": {
            "time_of_day": time_of_day,
            "day_of_week": day_of_week,
            "location": {
                "geo_cluster": geo_cluster,
                "poi_nearby": [],
            },
            "cabin": {
                "temperature_c": cabin_temperature_c,
                "humidity_pct": 50,
                "light_level": "bright",
            },
        },
        "vehicle_state": {
            "speed_kmh": speed_kmh,
            "battery_soc_pct": 80,
            "current_app": "assistant",
            "bluetooth_connected": False,
            "trip_duration_min": 15,
        },
        "affective_state": {
            "driver_mood": driver_mood,
            "stress_level": stress_level,
            "fatigue_score": 0.1,
        },
        "recent_interactions": recent_interactions or [],
        "oem_extensions": {},
    }
    return json.dumps(uco, ensure_ascii=False)


import re as _re
import unicodedata as _unicodedata

# Sensitive data patterns that must never be stored or returned
_SENSITIVE_PATTERNS = [
    _re.compile(r"\d{15,19}"),            # bank card numbers
    _re.compile(r"\d{17}[\dXx]"),         # Chinese ID card
    _re.compile(r"密码\S*\s*\S+"),        # password mentions
]
_SENSITIVE_KEYWORDS = {"银行卡", "身份证", "密码", "password", "credit card", "ssn"}

# Chinese semantic synonym groups for better retrieval
_SYNONYM_GROUPS = [
    {"音乐", "歌", "歌曲", "歌单", "播放", "曲目", "乐曲"},
    {"空调", "温度", "制冷", "制热", "暖风", "冷风"},
    {"导航", "路线", "目的地", "去"},
    {"座椅", "加热", "靠背", "通风"},
]


def _extract_chinese_bigrams(text: str) -> List[str]:
    """Extract overlapping 2-char bigrams from Chinese text."""
    chars = [ch for ch in text if '\u4e00' <= ch <= '\u9fff']
    return [chars[i] + chars[i + 1] for i in range(len(chars) - 1)]

def _is_sensitive(text: str) -> bool:
    """Return True if *text* contains sensitive personal data."""
    text_lower = text.lower()
    if any(kw in text_lower for kw in _SENSITIVE_KEYWORDS):
        return True
    return any(pat.search(text) for pat in _SENSITIVE_PATTERNS)

def _expand_query_with_synonyms(query: str) -> set:
    """Expand query keywords with known synonyms."""
    expanded = set()
    for group in _SYNONYM_GROUPS:
        if any(kw in query for kw in group):
            expanded.update(group)
    return expanded


class FallbackMemoryStore:
    """In-memory store used when gRPC stubs are unavailable.

    Provides knowledge-update semantics (newer entries supersede older ones
    on the same topic), sensitive-data filtering, feedback-based scoring,
    and Chinese-aware keyword + bigram retrieval.
    """

    def __init__(self):
        # emu_id -> {"text", "user_id", "action", "timestamp", "strength", "seq"}
        self._memories: Dict[str, Dict[str, Any]] = {}
        self._seq_counter: int = 0
        # Track supersede relationships: old_emu_id -> new_emu_id
        self._superseded: Dict[str, str] = {}
        # Index for faster retrieval: keyword -> set of emu_ids
        self._keyword_index: Dict[str, set] = {}
        # Cache for computed similarities
        self._similarity_cache: Dict[tuple, float] = {}

    def store(self, emu_id: str, uco_json: str) -> None:
        """Parse a UCO JSON string and store its key fields.

        Sensitive data (bank cards, ID numbers, passwords) is rejected.
        """
        try:
            uco = json.loads(uco_json)
        except (json.JSONDecodeError, TypeError):
            return
        raw_text = uco.get("intent", {}).get("raw_text", "")
        user_id = uco.get("user", {}).get("user_id", "")
        action = uco.get("intent", {}).get("parsed_action", "")
        timestamp = uco.get("timestamp", "")

        if not raw_text:
            return

        # Reject sensitive data
        if _is_sensitive(raw_text):
            return

        self._seq_counter += 1
        memory_entry = {
            "text": raw_text,
            "user_id": user_id,
            "action": action,
            "timestamp": timestamp,
            "strength": 1.0,
            "seq": self._seq_counter,
        }
        self._memories[emu_id] = memory_entry
        
        # Update keyword index for faster retrieval
        self._update_keyword_index(emu_id, raw_text)

    def _update_keyword_index(self, emu_id: str, text: str) -> None:
        """Update keyword index for faster retrieval."""
        # Extract keywords and bigrams
        text_lower = text.lower().replace("？", " ").replace("?", " ").replace("，", " ").replace("。", " ")
        keywords = set(kw for kw in text_lower.split() if len(kw) >= 1)
        bigrams = set(_extract_chinese_bigrams(text_lower))
        chars = set(ch for ch in text_lower if '\u4e00' <= ch <= '\u9fff')
        
        # Combine all terms for indexing
        all_terms = keywords.union(bigrams).union(chars)
        
        # Add emu_id to each term's posting list
        for term in all_terms:
            if term not in self._keyword_index:
                self._keyword_index[term] = set()
            self._keyword_index[term].add(emu_id)

    def apply_feedback(self, emu_id: str, feedback_type: str, modified_value: str = "") -> None:
        """Adjust memory strength based on user feedback.

        REJECTED feedback marks the memory as superseded so it is ranked
        lower than newer entries on the same topic.
        """
        if emu_id not in self._memories:
            return
        if feedback_type == "REJECTED":
            self._memories[emu_id]["strength"] = 0.1
        elif feedback_type == "ACCEPTED":
            self._memories[emu_id]["strength"] = min(
                1.0, self._memories[emu_id]["strength"] + 0.2
            )

    def retrieve(self, query: str, user_id: str = "", max_results: int = 5) -> List[RetrievalResult]:
        """Return memories whose text shares keywords / bigrams with *query*.

        Scoring combines keyword hits, Chinese bigram overlap, synonym
        expansion, and recency (sequence number).  Superseded (REJECTED)
        memories are penalised.
        """
        if not query:
            return []

        query_lower = query.lower().replace("？", " ").replace("?", " ").replace("，", " ").replace("。", " ")
        query_keywords = set(kw for kw in query_lower.split() if len(kw) >= 1)
        query_bigrams = set(_extract_chinese_bigrams(query_lower))
        synonym_keywords = _expand_query_with_synonyms(query_lower)
        query_chars = set(ch for ch in query_lower if '\u4e00' <= ch <= '\u9fff')

        # Use keyword index for candidate selection
        candidate_emu_ids = set()
        all_query_terms = query_keywords.union(query_bigrams).union(query_chars).union(synonym_keywords)
        
        # Find candidates that match any query term
        for term in all_query_terms:
            if term in self._keyword_index:
                candidate_emu_ids.update(self._keyword_index[term])
        
        if not candidate_emu_ids:
            return []

        max_seq = max((self._memories.get(eid, {}).get("seq", 0) for eid in candidate_emu_ids), default=1)

        scored: List[tuple] = []
        for emu_id in candidate_emu_ids:
            if emu_id not in self._memories:
                continue
                
            mem = self._memories[emu_id]
            if user_id and mem["user_id"] and mem["user_id"] != user_id:
                continue
            mem_text_lower = mem["text"].lower()

            # Calculate similarity score using multiple features
            score = self._calculate_similarity_score(
                query_keywords, query_bigrams, query_chars, synonym_keywords,
                mem_text_lower, mem
            )

            if score <= 0:
                continue

            # Recency bonus: newer memories score slightly higher
            recency_bonus = 0.2 * (mem["seq"] / max_seq) if max_seq > 0 else 0.0

            # Strength penalty for REJECTED memories
            strength_factor = mem["strength"]

            final_score = (score + recency_bonus) * strength_factor
            scored.append((final_score, emu_id, mem))

        # Sort by score descending, then by seq descending (newer first)
        scored.sort(key=lambda x: (x[0], x[2]["seq"]), reverse=True)

    def _calculate_similarity_score(self, query_keywords, query_bigrams, query_chars, 
                                  synonym_keywords, mem_text_lower, mem):
        """Calculate similarity score between query and memory text."""
        cache_key = (tuple(sorted(query_keywords)), tuple(sorted(query_bigrams)), 
                     tuple(sorted(query_chars)), tuple(sorted(synonym_keywords)), 
                     mem_text_lower)
        
        if cache_key in self._similarity_cache:
            return self._similarity_cache[cache_key]

        # Keyword hits (full token match)
        keyword_hits = sum(1 for kw in query_keywords if kw in mem_text_lower)

        # Chinese bigram overlap
        mem_bigrams = set(_extract_chinese_bigrams(mem_text_lower))
        bigram_hits = len(query_bigrams & mem_bigrams)

        # Synonym expansion hits
        synonym_hits = sum(1 for kw in synonym_keywords if kw in mem_text_lower)

        # Single Chinese character overlap (for short queries like "空调")
        char_hits = sum(1 for ch in query_chars if ch in mem_text_lower)

        raw_score = (
            keyword_hits * 4.0
            + bigram_hits * 3.0
            + synonym_hits * 2.0
            + char_hits * 1.0
        )

        # Cache the result
        self._similarity_cache[cache_key] = raw_score
        return raw_score

        results = []
        for rank, (score, emu_id, mem) in enumerate(scored[:max_results]):
            normalised_score = min(1.0, score / max(10.0, score + 2.0))
            results.append(RetrievalResult(
                memory_id=emu_id,
                source_type="EMU",
                score=normalised_score,
                engram_strength=mem["strength"],
                snippet=mem["text"],
                source_reference=mem["action"],
                confidence=normalised_score,
                explanation=f"fallback match (rank {rank + 1})",
            ))
        return results

    def find_best_action_for_context(
        self, query: str, user_id: str = "", action_type: str = ""
    ) -> Optional[SuggestedAction]:
        """Search stored memories for the best matching action value.

        Used by ``process_context`` to generate a ``SuggestedAction`` in
        fallback mode.  Returns ``None`` when no relevant memory exists.

        When the query itself does not directly match stored memories
        (e.g. "早上好" has no keyword overlap with "空调26度"), we fall
        back to searching by *action_type* among the user's memories and
        return the most recent (highest seq) match.
        """
        results = self.retrieve(query, user_id=user_id, max_results=10)

        # If direct retrieval found nothing useful, try action-type search
        if not results and action_type:
            results = self._retrieve_by_action_type(action_type, user_id)

        if not results:
            return None

        # Prefer the highest-strength, most-recent result for value extraction
        # Sort by strength desc, then seq desc to get the latest active memory
        sorted_results = sorted(
            results,
            key=lambda r: (r.engram_strength, r.score),
            reverse=True,
        )
        best = sorted_results[0]
        snippet = best.snippet

        # Try to extract a numeric value (e.g. "26度" → "26")
        num_match = _re.search(r'(\d+(?:\.\d+)?)\s*(?:度|℃|°)', snippet)
        if num_match:
            return SuggestedAction(
                action_type=action_type or best.source_reference,
                action_value=num_match.group(1),
                confidence=best.confidence,
                explanation=f"Inferred from: {snippet[:80]}",
                source_reference=best.memory_id,
            )

        # Try to extract a quoted or bracketed value
        bracket_match = _re.search(r'[「『"](.*?)[」』"]', snippet)
        if bracket_match:
            return SuggestedAction(
                action_type=action_type or best.source_reference,
                action_value=bracket_match.group(1),
                confidence=best.confidence,
                explanation=f"Inferred from: {snippet[:80]}",
                source_reference=best.memory_id,
            )

        # Fall back to the most relevant keyword from the snippet
        return SuggestedAction(
            action_type=action_type or best.source_reference,
            action_value=snippet[:50],
            confidence=best.confidence * 0.8,
            explanation=f"Inferred from: {snippet[:80]}",
            source_reference=best.memory_id,
        )

    def _retrieve_by_action_type(
        self, action_type: str, user_id: str = ""
    ) -> List[RetrievalResult]:
        """Retrieve memories filtered by action type, sorted by recency.

        This is used as a fallback when keyword-based retrieval fails
        (e.g. query "早上好" doesn't match any stored text, but the
        action_type CLIMATE_ADJUST can find relevant temperature memories).
        """
        matches = []
        for emu_id, mem in self._memories.items():
            if user_id and mem["user_id"] and mem["user_id"] != user_id:
                continue
            if mem["action"] == action_type:
                normalised_score = 0.5 * mem["strength"]
                matches.append(RetrievalResult(
                    memory_id=emu_id,
                    source_type="EMU",
                    score=normalised_score,
                    engram_strength=mem["strength"],
                    snippet=mem["text"],
                    source_reference=mem["action"],
                    confidence=normalised_score,
                    explanation="action-type fallback",
                ))
        # Sort by strength desc, then seq desc (most recent first)
        matches.sort(
            key=lambda r: (
                r.engram_strength,
                self._memories.get(r.memory_id, {}).get("seq", 0),
            ),
            reverse=True,
        )
        return matches[:5]

    def clear(self, user_id: str = "") -> int:
        """Remove memories, optionally filtered by *user_id*."""
        if not user_id:
            count = len(self._memories)
            self._memories.clear()
            self._superseded.clear()
            self._keyword_index.clear()
            self._similarity_cache.clear()
            return count
        to_delete = [eid for eid, m in self._memories.items() if m["user_id"] == user_id]
        for eid in to_delete:
            del self._memories[eid]
            self._superseded.pop(eid, None)
            # Remove from keyword index
            for term, emu_set in self._keyword_index.items():
                emu_set.discard(eid)
        return len(to_delete)


class NeuroMemClient:
    """
    High-level gRPC client for NeuroMem service.

    When gRPC is available (proto stubs compiled), uses real gRPC calls.
    Otherwise falls back to an in-memory store for offline testing.
    """

    def __init__(
        self,
        endpoint: str = "localhost:50051",
        timeout: float = 5.0,
        allow_fallback: bool = True,
    ):
        self.endpoint = endpoint
        self.timeout = timeout
        self._stub = None
        self._channel = None
        self._use_grpc = False
        self._allow_fallback = allow_fallback
        self._fallback_store = FallbackMemoryStore()

        try:
            # Attempt to import generated proto stubs
            import neuromem_pb2
            import neuromem_pb2_grpc
            self._pb2 = neuromem_pb2
            self._pb2_grpc = neuromem_pb2_grpc
            self._channel = grpc.insecure_channel(endpoint)
            self._stub = neuromem_pb2_grpc.NeuroMemGrpcServiceStub(self._channel)
            self._use_grpc = True
            logger.info("Connected to NeuroMem via gRPC at %s", endpoint)
        except ImportError:
            logger.warning(
                "gRPC stubs not found. Using JSON fallback mode. "
                "Run 'python -m grpc_tools.protoc' to generate stubs."
            )
            self._use_grpc = False

        if not self._use_grpc and not self._allow_fallback:
            raise RuntimeError(
                "gRPC 不可用，但已使用 --disable-fallback：禁止客户端内存回退。"
                "请启动 neuromem_server、安装 grpcio 与 proto 桩，并确保可连接 "
                f"{endpoint}"
            )

    def close(self):
        if self._channel:
            self._channel.close()

    def process_context(self, uco_json: str, request_id: str = "") -> ProcessContextResponse:
        """Call ProcessContext RPC."""
        if not request_id:
            request_id = f"req_{uuid4().hex[:12]}"

        if self._use_grpc:
            request = self._pb2.ProcessContextRequest(
                uco_json=uco_json,
                request_id=request_id,
            )
            response = self._stub.ProcessContext(request, timeout=self.timeout)
            result = ProcessContextResponse(
                error_code=response.error_code,
                error_message=response.error_message,
                emu_id=response.emu_id,
                processing_time_ms=response.processing_time_ms,
                decision_path=response.decision_path,
            )
            if response.HasField("suggested_action"):
                sa = response.suggested_action
                result.suggested_action = SuggestedAction(
                    action_type=sa.action_type,
                    action_value=sa.action_value,
                    confidence=sa.confidence,
                    explanation=sa.explanation,
                    source_reference=sa.source_reference,
                    retrieval_latency_ms=sa.retrieval_latency_ms,
                    context_tokens_used=sa.context_tokens_used,
                )
            return result
        else:
            # Fallback: store in memory, generate suggested_action from history
            emu_id = f"emu_{uuid4().hex[:12]}"
            self._fallback_store.store(emu_id, uco_json)

            # Try to generate a suggested action from existing memories
            suggested = None
            try:
                uco = json.loads(uco_json)
                raw_text = uco.get("intent", {}).get("raw_text", "")
                uid = uco.get("user", {}).get("user_id", "")
                action = uco.get("intent", {}).get("parsed_action", "")
                if raw_text:
                    suggested = self._fallback_store.find_best_action_for_context(
                        raw_text, user_id=uid, action_type=action,
                    )
            except (json.JSONDecodeError, TypeError):
                pass

            return ProcessContextResponse(
                emu_id=emu_id,
                suggested_action=suggested,
                processing_time_ms=5.0,
                decision_path="NORMAL_RETRIEVAL",
            )

    def retrieve_memory(
        self,
        query: str,
        user_id: str = "",
        context_fingerprint: str = "",
        max_results: int = 5,
        task_type: str = "PARTICIPATORY_DIALOG",
    ) -> RetrieveMemoryResponse:
        """Call RetrieveMemory RPC."""
        if self._use_grpc:
            request = self._pb2.RetrieveMemoryRequest(
                query=query,
                user_id=user_id,
                context_fingerprint=context_fingerprint,
                max_results=max_results,
                task_type=task_type,
            )
            response = self._stub.RetrieveMemory(request, timeout=self.timeout)
            result = RetrieveMemoryResponse(
                error_code=response.error_code,
                error_message=response.error_message,
                retrieval_time_ms=response.retrieval_time_ms,
                confidence=response.confidence,
                explanation=response.explanation,
            )
            for item in response.results:
                result.results.append(RetrievalResult(
                    memory_id=item.memory_id,
                    source_type=item.source_type,
                    score=item.score,
                    engram_strength=item.engram_strength,
                    snippet=item.snippet,
                    source_reference=item.source_reference,
                    confidence=item.confidence,
                    explanation=item.explanation,
                ))
            return result
        else:
            # Fallback: search in-memory store
            results = self._fallback_store.retrieve(query, user_id=user_id, max_results=max_results)
            overall_confidence = max((r.confidence for r in results), default=0.0)
            return RetrieveMemoryResponse(
                results=results,
                confidence=overall_confidence,
                retrieval_time_ms=1.0,
                explanation="fallback keyword-based retrieval",
            )

    def provide_feedback(
        self,
        emu_id: str,
        feedback_type: str = "ACCEPTED",
        modified_value: str = "",
        user_id: str = "",
    ) -> FeedbackResponse:
        """Call ProvideFeedback RPC."""
        if self._use_grpc:
            request = self._pb2.ProvideFeedbackRequest(
                emu_id=emu_id,
                feedback_type=feedback_type,
                modified_value=modified_value,
                user_id=user_id,
            )
            response = self._stub.ProvideFeedback(request, timeout=self.timeout)
            return FeedbackResponse(
                error_code=response.error_code,
                error_message=response.error_message,
                new_strength=response.new_strength,
                new_state=response.new_state,
            )
        else:
            self._fallback_store.apply_feedback(emu_id, feedback_type, modified_value)
            new_strength = 0.1 if feedback_type == "REJECTED" else 0.8
            new_state = "SUPERSEDED" if feedback_type == "REJECTED" else "ACTIVE"
            return FeedbackResponse(new_strength=new_strength, new_state=new_state)

    def get_memory_summary(self, user_id: str = "") -> MemorySummaryResponse:
        """Call GetMemorySummary RPC."""
        if self._use_grpc:
            request = self._pb2.GetMemorySummaryRequest(user_id=user_id)
            response = self._stub.GetMemorySummary(request, timeout=self.timeout)
            return MemorySummaryResponse(
                error_code=response.error_code,
                total_emu_count=response.total_emu_count,
                total_smk_count=response.total_smk_count,
                total_skill_count=response.total_skill_count,
                working_memory_context=response.working_memory_context,
            )
        else:
            return MemorySummaryResponse()

    def clear_memories(
        self,
        user_id: str = "",
        clear_scope: str = "ALL",
        memory_ids: Optional[List[str]] = None,
    ) -> int:
        """Call ClearMemories RPC. Returns number of EMUs deleted."""
        if self._use_grpc:
            request = self._pb2.ClearMemoriesRequest(
                user_id=user_id,
                clear_scope=clear_scope,
                memory_ids=memory_ids or [],
            )
            response = self._stub.ClearMemories(request, timeout=self.timeout)
            return response.emus_deleted
        else:
            return self._fallback_store.clear(user_id=user_id)

    def get_system_status(self) -> SystemStatusResponse:
        """Call GetSystemStatus RPC."""
        if self._use_grpc:
            request = self._pb2.GetSystemStatusRequest()
            response = self._stub.GetSystemStatus(request, timeout=self.timeout)
            return SystemStatusResponse(
                healthy=response.healthy,
                ram_usage_bytes=response.ram_usage_bytes,
                ram_limit_bytes=response.ram_limit_bytes,
                cpu_usage_percent=response.cpu_usage_percent,
                total_emu_count=response.total_emu_count,
                index_healthy=response.index_healthy,
                encryption_healthy=response.encryption_healthy,
                ready=bool(getattr(response, "ready", False)),
                domain=str(getattr(response, "domain", "") or ""),
                platform_adapter_bound=bool(
                    getattr(response, "platform_adapter_bound", False)
                ),
                build_version=str(getattr(response, "build_version", "") or ""),
            )
        else:
            return SystemStatusResponse()

    def get_diagnostics(self, include_resolved: bool = False) -> List[DiagnosticEntry]:
        """Call GetDiagnostics RPC."""
        if self._use_grpc:
            request = self._pb2.GetDiagnosticsRequest(include_resolved=include_resolved)
            response = self._stub.GetDiagnostics(request, timeout=self.timeout)
            return [
                DiagnosticEntry(
                    dtc_code=d.dtc_code,
                    severity=d.severity,
                    message=d.message,
                    timestamp=d.timestamp,
                    resolved=d.resolved,
                )
                for d in response.diagnostics
            ]
        else:
            return []

    def rebuild_indexes(self, index_type: str = "AUTO") -> int:
        """Call RebuildIndexes RPC. Returns error code."""
        if self._use_grpc:
            request = self._pb2.RebuildIndexesRequest(index_type=index_type)
            response = self._stub.RebuildIndexes(request, timeout=self.timeout)
            return response.error_code
        else:
            return 0

    def on_session_start(
        self,
        session_id: str,
        user_id: str = "",
        home_id: str = "",
        robot_id: str = "",
    ) -> int:
        """Call OnSessionStart (falls back to OnTripStart if stubs are old)."""
        if not self._use_grpc:
            return 0
        if hasattr(self._pb2, "OnSessionStartRequest") and hasattr(self._stub, "OnSessionStart"):
            request = self._pb2.OnSessionStartRequest(
                session_id=session_id,
                user_id=user_id,
                home_id=home_id,
                robot_id=robot_id,
            )
            response = self._stub.OnSessionStart(request, timeout=self.timeout)
            return response.error_code
        return self.on_trip_start(session_id, user_id)

    def on_session_end(self, session_id: str, user_id: str = "") -> TripEndResponse:
        """Call OnSessionEnd (falls back to OnTripEnd if stubs are old)."""
        if not self._use_grpc:
            return TripEndResponse()
        if hasattr(self._pb2, "OnSessionEndRequest") and hasattr(self._stub, "OnSessionEnd"):
            request = self._pb2.OnSessionEndRequest(
                session_id=session_id,
                user_id=user_id,
            )
            response = self._stub.OnSessionEnd(request, timeout=self.timeout)
            return TripEndResponse(
                error_code=response.error_code,
                emus_flushed=response.emus_flushed,
                flush_time_ms=response.flush_time_ms,
            )
        return self.on_trip_end(session_id, user_id)

    def on_trip_start(self, trip_chain_id: str, user_id: str = "") -> int:
        """Legacy alias of OnSessionStart."""
        if self._use_grpc:
            request = self._pb2.OnTripStartRequest(
                trip_chain_id=trip_chain_id,
                user_id=user_id,
            )
            response = self._stub.OnTripStart(request, timeout=self.timeout)
            return response.error_code
        else:
            return 0

    def on_trip_end(self, trip_chain_id: str, user_id: str = "") -> TripEndResponse:
        """Legacy alias of OnSessionEnd."""
        if self._use_grpc:
            request = self._pb2.OnTripEndRequest(
                trip_chain_id=trip_chain_id,
                user_id=user_id,
            )
            response = self._stub.OnTripEnd(request, timeout=self.timeout)
            return TripEndResponse(
                error_code=response.error_code,
                emus_flushed=response.emus_flushed,
                flush_time_ms=response.flush_time_ms,
            )
        else:
            return TripEndResponse()

    def update_embodiment_state(
        self,
        *,
        place_id: Optional[str] = None,
        battery_pct: Optional[float] = None,
        ambient_c: Optional[float] = None,
        human_count: Optional[int] = None,
        mode: Optional[str] = None,
        home_id: Optional[str] = None,
        robot_id: Optional[str] = None,
        emergency_stop: Optional[bool] = None,
        stress_proxy: Optional[float] = None,
        user_id: Optional[str] = None,
        state_json: str = "",
        start_session: bool = False,
        session_id: str = "",
    ) -> Dict[str, Any]:
        """Push live robot embodiment into the C++ PlatformAdapter via gRPC."""
        if not self._use_grpc:
            return {"error_code": 0, "offline": True}
        if not hasattr(self._pb2, "UpdateEmbodimentStateRequest"):
            return {"error_code": -1, "error_message": "stub missing UpdateEmbodimentState"}
        kwargs: Dict[str, Any] = {
            "state_json": state_json or "",
            "start_session": start_session,
            "session_id": session_id or "",
        }
        if place_id is not None:
            kwargs["place_id"] = place_id
        if battery_pct is not None:
            kwargs["battery_pct"] = float(battery_pct)
        if ambient_c is not None:
            kwargs["ambient_c"] = float(ambient_c)
        if human_count is not None:
            kwargs["human_count"] = int(human_count)
        if mode is not None:
            kwargs["mode"] = mode
        if home_id is not None:
            kwargs["home_id"] = home_id
        if robot_id is not None:
            kwargs["robot_id"] = robot_id
        if emergency_stop is not None:
            kwargs["emergency_stop"] = bool(emergency_stop)
        if stress_proxy is not None:
            kwargs["stress_proxy"] = float(stress_proxy)
        if user_id is not None:
            kwargs["user_id"] = user_id
        request = self._pb2.UpdateEmbodimentStateRequest(**kwargs)
        response = self._stub.UpdateEmbodimentState(request, timeout=self.timeout)
        return {
            "error_code": response.error_code,
            "error_message": response.error_message,
            "place_id": response.place_id,
            "battery_pct": response.battery_pct,
            "mode": response.mode,
            "robot_id": response.robot_id,
            "session_active": response.session_active,
            "session_id": response.session_id,
        }

    def get_embodiment_state(self) -> Dict[str, Any]:
        """Read current embodiment state from the C++ PlatformAdapter."""
        if not self._use_grpc:
            return {"error_code": 0, "offline": True}
        if not hasattr(self._pb2, "GetEmbodimentStateRequest"):
            return {"error_code": -1, "error_message": "stub missing GetEmbodimentState"}
        request = self._pb2.GetEmbodimentStateRequest()
        response = self._stub.GetEmbodimentState(request, timeout=self.timeout)
        return {
            "error_code": response.error_code,
            "error_message": response.error_message,
            "place_id": response.place_id,
            "battery_pct": response.battery_pct,
            "ambient_c": response.ambient_c,
            "human_count": response.human_count,
            "mode": response.mode,
            "home_id": response.home_id,
            "robot_id": response.robot_id,
            "emergency_stop": response.emergency_stop,
            "stress_proxy": response.stress_proxy,
            "user_id": response.user_id,
            "session_active": response.session_active,
            "session_id": response.session_id,
        }
