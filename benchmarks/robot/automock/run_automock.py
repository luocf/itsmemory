#!/usr/bin/env python3
"""
Robot MemStone automated test platform (automock).

Stages:
  1) generate datasets
  2) RCO/UCO contract checks
  3) dataset lint + gate thresholds
  4) dialogue Agent harness (remember / recall policy) offline
  5) optional live gRPC E2E (+ Agent scenarios)
  6) JSON + JUnit reports
"""

from __future__ import annotations

import argparse
import json
import socket
import sys
import time
from pathlib import Path
from typing import Any, Dict, List

ROOT = Path(__file__).resolve().parents[3]
ROBOT = Path(__file__).resolve().parents[1]
AUTO = Path(__file__).resolve().parent
sys.path.insert(0, str(ROBOT))
sys.path.insert(0, str(ROBOT.parent))
sys.path.insert(0, str(AUTO))

from dataset_lint import lint_dir  # noqa: E402
from dialogue_agent import run_live_suite, run_offline_suite  # noqa: E402
from generate_robot_datasets import main as generate_main  # noqa: E402
from junit_report import write_junit  # noqa: E402
from rco_builder import ACTION_MAP, build_rco, rco_to_uco_json, validate_rco_required  # noqa: E402
from scale_retrieval_probe import run_probe as run_scale_retrieval_probe  # noqa: E402
from sim_hil import run_live_suite as run_sim_hil_live  # noqa: E402
from sim_hil import run_offline_suite as run_sim_hil_offline  # noqa: E402
from tenant_policy import scoped_user_id  # noqa: E402

DATA_DIR = ROOT / "data" / "benchmarks" / "robot"
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"
GATES_PATH = AUTO / "gates.yaml"
ACTIONS_PATH = ROOT / "config" / "profiles" / "robot_actions.json"
STATE_EXAMPLE_PATH = ROOT / "config" / "profiles" / "robot_state.example.json"
STATE_PUBLISHER = ROOT / "scripts" / "robot_state_publisher.py"


def load_gates() -> Dict[str, Any]:
    # Minimal YAML subset loader (avoid PyYAML dependency): key: value and nested by indent 2.
    text = GATES_PATH.read_text(encoding="utf-8")
    root: Dict[str, Any] = {}
    stack: List[tuple[int, Dict[str, Any]]] = [(0, root)]
    for raw in text.splitlines():
        line = raw.split("#", 1)[0].rstrip()
        if not line.strip():
            continue
        indent = len(line) - len(line.lstrip(" "))
        key, _, val = line.strip().partition(":")
        key = key.strip()
        val = val.strip()
        while stack and indent < stack[-1][0]:
            stack.pop()
        cur = stack[-1][1]
        if val == "":
            nxt: Dict[str, Any] = {}
            cur[key] = nxt
            stack.append((indent + 2, nxt))
        else:
            if val.lower() in ("true", "false"):
                cur[key] = val.lower() == "true"
            else:
                try:
                    if "." in val:
                        cur[key] = float(val)
                    else:
                        cur[key] = int(val)
                except ValueError:
                    cur[key] = val.strip('"').strip("'")
    return root


def port_open(host: str, port: int) -> bool:
    try:
        with socket.create_connection((host, port), timeout=0.5):
            return True
    except OSError:
        return False


def stage_generate(scale: int) -> Dict[str, Any]:
    sys.argv = [
        "generate_robot_datasets.py",
        "--out",
        str(DATA_DIR),
        "--scale",
        str(scale),
        "--with-scale-pack",
        "--large-events",
        "2800",
    ]
    generate_main()
    files = list(DATA_DIR.glob("*.json"))
    return {"passed": len(files) > 0, "files": len(files)}


def stage_contracts() -> Dict[str, Any]:
    rco = build_rco(
        context_id="auto_contract_1",
        session_id="session_automock",
        user_id="alice",
        raw_text="把钥匙放在玄关托盘",
        parsed_action="PICK_PLACE",
        place_id="home_entry",
        nearby_objects=["钥匙", "托盘"],
        visual_objects=[
            {
                "object_type": "keys",
                "display_name": "钥匙",
                "location": "玄关托盘",
                "confidence": 0.95,
            }
        ],
        home_id="home_demo",
        robot_id="robot_sim_01",
    )
    errors = validate_rco_required(rco)
    payload = json.loads(rco_to_uco_json(rco))  # robot-0.1 RCO (no cabin shim)
    action_profile = json.loads(ACTIONS_PATH.read_text(encoding="utf-8"))
    profile_ids = {a["id"] for a in action_profile.get("actions", [])}
    scene = (payload.get("visual_perception") or {}).get("scene_objects") or []
    tenant = scoped_user_id("home_demo", "alice", robot_id="robot_sim_01", role="host")
    tenant_b = scoped_user_id("home_demo", "alice", robot_id="robot_b", role="host")
    guest = scoped_user_id("home_demo", "guest_bob", robot_id="robot_sim_01", role="guest")
    checks = {
        "rco_valid": not errors,
        "schema_robot_0_1": payload.get("schema_version") == "robot-0.1",
        "session_id_present": payload.get("session_id") == "session_automock",
        # Round23 soft-deprecation: public robot-0.1 must not require / emit trip_chain_id.
        "session_id_public_only": bool(payload.get("session_id")) and "trip_chain_id" not in payload,
        "trip_chain_id_not_required": "trip_chain_id"
        not in set((json.loads((ROOT / "schemas" / "robot_uco_v0.json").read_text(encoding="utf-8")).get("required") or [])),
        "place_id_present": (payload.get("spatial") or {}).get("place_id") == "home_entry",
        "home_id_root": payload.get("home_id") == "home_demo",
        "robot_id_root": payload.get("robot_id") == "robot_sim_01",
        "role_host": (payload.get("user") or {}).get("role") == "host",
        "no_cabin_shim": "cabin" not in (payload.get("environment") or {}),
        "no_vehicle_shim": "vehicle_state" not in payload,
        "tenant_host_shared_robot": tenant == "h:home_demo|r:*|role:host|u:alice",
        "tenant_cross_robot_same_host_key": tenant == tenant_b,
        "guest_scope_format": "|role:guest|" in guest and "|r:robot_sim_01|" in guest,
        "visual_scene_objects_mapped": len(scene) == 1 and scene[0].get("display_name") == "钥匙",
        "action_map_covers_pick_place": "PICK_PLACE" in ACTION_MAP,
        "action_profile_loaded": "PICK_PLACE" in profile_ids,
        "safety_no_motion": action_profile.get("safety", {}).get("memory_emits_motion") is False,
    }

    # Round8: embodiment state example + atomic publisher
    state_ok = False
    publisher_ok = False
    if STATE_EXAMPLE_PATH.is_file() and STATE_PUBLISHER.is_file():
        example = json.loads(STATE_EXAMPLE_PATH.read_text(encoding="utf-8"))
        required = {"place_id", "battery_pct", "mode", "home_id", "robot_id"}
        state_ok = required.issubset(example.keys())
        sys.path.insert(0, str(ROOT / "scripts"))
        from robot_state_publisher import write_state  # noqa: WPS433

        tmp = OUT_DIR / "_tmp_robot_state_contract.json"
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        doc = write_state(tmp, {"place_id": "home_contract", "battery_pct": 12.0}, merge=False)
        publisher_ok = doc.get("place_id") == "home_contract" and tmp.is_file()
        try:
            tmp.unlink()
        except OSError:
            pass
    checks["robot_state_example"] = state_ok
    checks["robot_state_publisher"] = publisher_ok

    # Round9: regenerated stubs expose embodiment RPCs
    try:
        import neuromem_pb2  # noqa: WPS433
        import neuromem_pb2_grpc  # noqa: WPS433

        checks["grpc_update_embodiment_stub"] = hasattr(
            neuromem_pb2, "UpdateEmbodimentStateRequest"
        ) and hasattr(neuromem_pb2_grpc, "NeuroMemGrpcServiceStub")
        checks["grpc_get_embodiment_stub"] = hasattr(neuromem_pb2, "GetEmbodimentStateRequest")
        checks["grpc_bridge_script"] = (ROOT / "scripts" / "robot_grpc_state_bridge.py").is_file()
        # Servicer declares RPC handlers even before a channel exists.
        checks["grpc_update_embodiment_servicer"] = hasattr(
            neuromem_pb2_grpc.NeuroMemGrpcServiceServicer, "UpdateEmbodimentState"
        )
    except Exception:
        checks["grpc_update_embodiment_stub"] = False
        checks["grpc_get_embodiment_stub"] = False
        checks["grpc_bridge_script"] = False
        checks["grpc_update_embodiment_servicer"] = False

    prod_conf = ROOT / "config" / "neuromem_robot_prod.conf"
    checks["prod_conf_present"] = prod_conf.is_file()
    if prod_conf.is_file():
        text = prod_conf.read_text(encoding="utf-8")
        checks["prod_guest_ttl_72"] = "guest_ttl_hours = 72" in text
        checks["prod_domain_robot"] = "name = robot" in text
    else:
        checks["prod_guest_ttl_72"] = False
        checks["prod_domain_robot"] = False
    checks["release_gate_script"] = (ROOT / "scripts" / "run_robot_release_gate.sh").is_file()
    checks["production_readiness_doc"] = (
        ROOT / "docs" / "robot" / "21-Production-Readiness.md"
    ).is_file()
    checks["evidence_acceptance_doc"] = (
        ROOT / "docs" / "robot" / "22-Evidence-and-Acceptance.md"
    ).is_file()
    checks["memory_control_doc"] = (
        ROOT / "docs" / "robot" / "23-Memory-Control-and-Agent-Harness.md"
    ).is_file()
    checks["dialogue_agent_module"] = (AUTO / "dialogue_agent.py").is_file()
    agent_scenarios = list((AUTO / "agent_scenarios").glob("*.json"))
    checks["agent_scenarios_present"] = len(agent_scenarios) >= 18
    checks["quadruped_suite_present"] = (
        DATA_DIR / "quadruped_patrol_memory.json"
    ).is_file()
    try:
        actions_doc = json.loads(ACTIONS_PATH.read_text(encoding="utf-8"))
        action_ids = {a.get("id") for a in (actions_doc.get("actions") or [])}
        checks["quadruped_actions_present"] = {"PATROL", "FOLLOW", "DOCK", "ZONE_AVOID"}.issubset(
            action_ids
        )
    except (OSError, json.JSONDecodeError, TypeError):
        checks["quadruped_actions_present"] = False
    checks["quadruped_agent_scenario"] = any(
        "quadruped" in p.name for p in agent_scenarios
    )
    checks["quadruped_prd_doc"] = (
        ROOT / "docs" / "robot" / "55-Complete-PRD-and-Gap-Analysis.md"
    ).is_file()
    checks["scale_retrieval_probe_module"] = (AUTO / "scale_retrieval_probe.py").is_file()
    spoof_scenarios = [
        p for p in agent_scenarios if "spoof" in p.name.lower() or "no_face_bind" in p.name.lower()
    ]
    checks["spoof_no_bind_scenario"] = len(spoof_scenarios) >= 1
    checks["cross_session_stress_scenario"] = any(
        "cross_session" in p.name for p in agent_scenarios
    )
    checks["forget_decay_scenario"] = any(
        "forget" in p.name or "decay" in p.name for p in agent_scenarios
    )
    checks["supersede_chain_scenario"] = any("supersede" in p.name for p in agent_scenarios)
    checks["spatial_multihop_scenario"] = any("spatial_multihop" in p.name for p in agent_scenarios)
    checks["skill_hint_reuse_scenario"] = any("skill_hint" in p.name for p in agent_scenarios)
    checks["mission_end_survive_scenario"] = any("mission_end" in p.name for p in agent_scenarios)
    checks["fusion_adoption_json"] = (
        ROBOT / "datasets" / "fusion_adoption.json"
    ).is_file()
    checks["fusion_adoption_doc"] = (
        ROOT / "docs" / "robot" / "49-OpenSource-Fusion-Adoption.md"
    ).is_file()
    checks["latest_fact_ranking_doc"] = (
        ROOT / "docs" / "robot" / "50-Latest-Fact-Ranking.md"
    ).is_file()
    checks["inprocess_memcap_doc"] = (
        ROOT / "docs" / "robot" / "51-InProcess-Memory-Capability-Gate.md"
    ).is_file()
    checks["inprocess_memcap_test"] = (
        ROOT / "test" / "unit" / "robot_memory_capability_service_test.cpp"
    ).is_file()
    checks["inprocess_memcap_verify_script"] = (
        ROOT / "scripts" / "run_robot_memory_capability_verify.sh"
    ).is_file()
    checks["agent_live_all_script"] = (
        ROOT / "scripts" / "run_robot_agent_live_all.sh"
    ).is_file()
    checks["agent_live_all_doc"] = (
        ROOT / "docs" / "robot" / "52-Live-Agent-Full-Pressure.md"
    ).is_file()
    checks["mac_orin_migration_doc"] = (
        ROOT / "docs" / "robot" / "53-Mac-to-Orin-Migration.md"
    ).is_file()
    checks["mac_selftest_script"] = (
        ROOT / "scripts" / "run_robot_mac_selftest.sh"
    ).is_file()
    checks["thousand_scale_eval_doc"] = (
        ROOT / "docs" / "robot" / "54-Thousand-Scale-Eval.md"
    ).is_file()
    checks["scale_pack_generator"] = (ROBOT / "generate_robot_scale_pack.py").is_file()
    scale_names = (
        "large_scale_home_memory.json",
        "opensource_locomo_adapt.json",
        "opensource_alfred_adapt.json",
        "opensource_personamem_adapt.json",
        "opensource_teach_adapt.json",
    )
    checks["scale_pack_fixtures_present"] = all(
        (DATA_DIR / name).is_file() for name in scale_names
    )
    try:
        ld = json.loads(
            (ROOT / "benchmarks" / "robot" / "datasets" / "lab_defaults.json").read_text(
                encoding="utf-8"
            )
        )
        dep = ld.get("deployment_path") or {}
        checks["deployment_path_mac_then_orin"] = (
            dep.get("strategy") == "mac_selftest_then_orin"
            and dep.get("current_phase") == "mac_debug_selftest"
            and (dep.get("orin") or {}).get("execute_now") is False
        )
    except (OSError, json.JSONDecodeError, TypeError):
        checks["deployment_path_mac_then_orin"] = False
    try:
        fr = (ROOT / "src" / "engine" / "car_retrieval" / "fusion_ranker.cpp").read_text(
            encoding="utf-8"
        )
        eg = (ROOT / "src" / "engine" / "entity_graph" / "entity_graph_store.cpp").read_text(
            encoding="utf-8"
        )
        svc = (ROOT / "src" / "service" / "neuromem_service.cpp").read_text(encoding="utf-8")
        checks["supersede_demotion_ok"] = (
            "applySupersedeDemotion" in fr
            and "listSupersededEmuIds" in eg
            and "applySupersedeDemotion" in svc
        )
    except OSError:
        checks["supersede_demotion_ok"] = False
    try:
        from fusion_adoption import load as fusion_load  # noqa: WPS433
        from fusion_adoption import render_md as fusion_md  # noqa: WPS433
        from fusion_adoption import sanity as fusion_sanity  # noqa: WPS433

        fd = fusion_load()
        fusion_sanity(fd)
        checks["fusion_adoption_ok"] = True
        (OUT_DIR / "FUSION_ADOPTION.md").write_text(fusion_md(fd), encoding="utf-8")
    except Exception:
        checks["fusion_adoption_ok"] = False
    checks["robot_memory_prd_doc"] = (
        ROOT / "docs" / "robot" / "33-Robot-Memory-PRD.md"
    ).is_file()
    checks["prd_story_coverage_catalog"] = (AUTO / "prd_story_coverage.json").is_file()
    checks["rm_acceptance_module"] = (AUTO / "rm_acceptance.py").is_file()
    checks["sim_hil_module"] = (AUTO / "sim_hil.py").is_file()
    checks["sim_hil_missions_present"] = len(list((AUTO / "sim_hil_missions").glob("*.json"))) >= 1
    checks["sim_hil_doc"] = (ROOT / "docs" / "robot" / "24-Sim-HIL-Integration.md").is_file()
    checks["sim_hil_runner_script"] = (ROOT / "scripts" / "run_robot_sim_hil.sh").is_file()
    platform_dir = ROOT / "benchmarks" / "robot" / "platform"
    checks["eval_platform_server"] = (platform_dir / "eval_platform_server.py").is_file()
    checks["eval_platform_html"] = (platform_dir / "eval_platform.html").is_file()
    checks["eval_platform_case_catalog"] = (platform_dir / "case_catalog.py").is_file()
    checks["eval_platform_runner_script"] = (
        ROOT / "scripts" / "run_robot_eval_platform.sh"
    ).is_file()
    checks["eval_platform_doc"] = (
        ROOT / "docs" / "robot" / "27-Eval-Platform-UI.md"
    ).is_file()
    checks["itsme_adapter_module"] = (ROBOT / "itsme_adapter.py").is_file()
    checks["itsme_faceid_doc"] = (
        ROOT / "docs" / "robot" / "28-Itsme-FaceID-Adapter.md"
    ).is_file()
    faceid_scenarios = [
        p for p in agent_scenarios if "faceid" in p.name.lower() or "itsme" in p.name.lower()
    ]
    checks["faceid_scenario_present"] = len(faceid_scenarios) >= 1
    # Opaque face_id only — builder must accept passenger_details without embeddings.
    face_rco = build_rco(
        context_id="face_probe",
        session_id="s_face",
        user_id="alice",
        raw_text="probe face",
        face_id="face_probe_01",
        passenger_details=[
            {"face_id": "face_probe_01", "display_name": "alice", "relationship": "host"}
        ],
    )
    face_user = face_rco.get("user") or {}
    checks["rco_face_id_opaque"] = face_user.get("face_id") == "face_probe_01"
    checks["rco_no_face_embedding"] = "embedding" not in json.dumps(face_rco).lower()
    try:
        from itsme_adapter import (  # noqa: WPS433
            load_itsme_backend,
            persona_to_rco_user_patch,
            recognize_persons,
        )

        backend = load_itsme_backend("mock")
        cards = recognize_persons(scene_hint="小丽", backend=backend)
        patch = persona_to_rco_user_patch(cards[0])
        checks["itsme_backend_pluggable"] = bool(cards) and patch.get("face_id") == "face_spouse_01"
        vendor = load_itsme_backend(
            "module:itsme_plugins.example_vendor_sdk:create_backend"
        )
        vcards = recognize_persons(scene_hint="小丽", backend=vendor)
        checks["itsme_vendor_plugin_ok"] = bool(vcards) and vcards[0].face_id == "face_spouse_01"
        from itsme_plugins.native_ctypes import (  # noqa: WPS433
            abi_self_check,
            persona_card_from_native,
            ItsMePersonaCard,
            resolve_itsme_lib,
        )

        abi = abi_self_check()
        checks["itsme_native_abi_ok"] = bool(abi.get("ok"))
        # Ensure mapper never exposes reid bytes into PersonaCard.extras
        probe = ItsMePersonaCard()
        probe.user_id = b"face_native_01"
        probe.display_name = b"native_user"
        probe.confidence = 0.91
        probe.reid_valid = 1
        probe.reid[0] = 0.5
        mapped = persona_card_from_native(probe)
        blob = str(mapped.extras).lower() if mapped else ""
        checks["itsme_native_strip_biometrics"] = (
            mapped is not None
            and mapped.face_id == "face_native_01"
            and "reid" not in blob
            and "0.5" not in blob
        )
        try:
            lib = resolve_itsme_lib()
            checks["itsme_native_lib_present"] = lib.is_file()
        except FileNotFoundError:
            checks["itsme_native_lib_present"] = False
        if checks["itsme_native_lib_present"]:
            from itsme_plugins.native_ctypes import NativeItsmeBackend  # noqa: WPS433

            eng = NativeItsmeBackend(load_models=False)
            try:
                # No frame → empty list (must not invent ids)
                empty = eng.recognize(scene_hint="小丽")
                checks["itsme_native_backend_ok"] = empty == []
            finally:
                eng.close()
        else:
            checks["itsme_native_backend_ok"] = True  # optional until dylib built
    except Exception:
        checks["itsme_backend_pluggable"] = False
        checks["itsme_vendor_plugin_ok"] = False
        checks["itsme_native_abi_ok"] = False
        checks["itsme_native_strip_biometrics"] = False
        checks["itsme_native_lib_present"] = False
        checks["itsme_native_backend_ok"] = False
    checks["itsme_vendor_plugin_module"] = (
        ROBOT / "itsme_plugins" / "example_vendor_sdk.py"
    ).is_file()
    checks["itsme_native_plugin_module"] = (
        ROBOT / "itsme_plugins" / "native_ctypes.py"
    ).is_file()
    checks["itsme_native_build_script"] = (
        ROOT / "scripts" / "build_itsme_native_dylib.sh"
    ).is_file()
    checks["open_datasets_catalog_present"] = (
        ROBOT / "datasets" / "open_datasets_catalog.json"
    ).is_file()
    checks["open_datasets_doc"] = (
        ROOT / "docs" / "robot" / "31-Open-Datasets-Survey.md"
    ).is_file()
    checks["faceid_dataset_probe_script"] = (
        ROOT / "scripts" / "run_robot_faceid_dataset_probe.sh"
    ).is_file()
    checks["faceid_pipeline_script"] = (
        ROOT / "scripts" / "run_robot_faceid_pipeline.sh"
    ).is_file()
    checks["faceid_synth_generator"] = (
        ROBOT / "generate_faceid_synthetic.py"
    ).is_file()
    try:
        from itsme_plugins.dataset_harness import (  # noqa: WPS433
            catalog_summary,
            optional_env_probe,
            self_test as faceid_dataset_self_test,
        )

        summary = catalog_summary()
        checks["open_datasets_catalog_ok"] = (
            summary.get("face_recognition", 0) >= 5
            and summary.get("liveness", 0) >= 3
            and summary.get("robot_memory", 0) >= 2
        )
        checks["faceid_dataset_harness_ok"] = bool(faceid_dataset_self_test().get("ok"))
        env_probe = optional_env_probe()
        checks["faceid_dataset_probe_optional"] = bool(env_probe.get("ok"))
    except Exception:
        checks["open_datasets_catalog_ok"] = False
        checks["faceid_dataset_harness_ok"] = False
        checks["faceid_dataset_probe_optional"] = False
    try:
        from itsme_plugins.faceid_pipeline import run_pipeline  # noqa: WPS433

        pipe = run_pipeline(ensure=True)
        pipe_path = OUT_DIR / "faceid_pipeline_report.json"
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        pipe_path.write_text(json.dumps(pipe, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        checks["faceid_pipeline_ok"] = bool(pipe.get("ok")) and int(pipe.get("n_patches") or 0) >= 2
        checks["faceid_synth_manifest_ok"] = (
            ROOT / "data" / "benchmarks" / "robot" / "faceid_synthetic" / "manifest.json"
        ).is_file()
        # Eval platform FaceID cases must list synthetic + open catalog entries
        sys.path.insert(0, str(ROBOT / "platform"))
        from case_catalog import list_faceid_cases  # noqa: WPS433

        fcases = list_faceid_cases({"stages": {"contracts": {"checks": checks}}})
        checks["eval_platform_faceid_cases"] = (
            len(fcases) >= 5 and any(c.get("id") == "faceid_synthetic_pipeline" for c in fcases)
        )
    except Exception:
        checks["faceid_pipeline_ok"] = False
        checks["faceid_synth_manifest_ok"] = False
        checks["eval_platform_faceid_cases"] = False
    ros_pkg = ROOT / "integrations" / "ros2" / "neuromem_robot_bridge"
    ros_node = ros_pkg / "neuromem_bridge_node.py"
    ros_pkg_node = ros_pkg / "neuromem_robot_bridge" / "bridge_node.py"
    checks["ros2_bridge_node"] = ros_node.is_file() and ros_pkg_node.is_file()
    checks["ros2_bridge_setup_py"] = (ros_pkg / "setup.py").is_file()
    checks["ros2_bridge_ament_resource"] = (
        ros_pkg / "resource" / "neuromem_robot_bridge"
    ).is_file()
    checks["ros2_bridge_launch"] = (ros_pkg / "launch" / "bridge.launch.py").is_file()
    checks["ros2_bridge_mock_script"] = (
        ROOT / "scripts" / "run_robot_ros_bridge_mock.sh"
    ).is_file()
    checks["ros2_bridge_doc"] = (
        ROOT / "docs" / "robot" / "29-ROS2-NeuroMem-Bridge.md"
    ).is_file()
    checks["nightly_live_script"] = (
        ROOT / "scripts" / "run_robot_nightly_live.sh"
    ).is_file()
    checks["lab_prepare_script"] = (
        ROOT / "scripts" / "lab_prepare_self_hosted.sh"
    ).is_file()
    checks["lab_runner_doc"] = (
        ROOT / "docs" / "robot" / "30-Lab-Self-Hosted-Runner.md"
    ).is_file()
    checks["lab_gate_script"] = (ROOT / "scripts" / "run_robot_lab_gate.sh").is_file()
    checks["software_ready_script"] = (
        ROOT / "scripts" / "run_robot_software_ready.sh"
    ).is_file()
    checks["software_ready_doc"] = (
        ROOT / "docs" / "robot" / "32-Software-Lab-Ready.md"
    ).is_file()
    checks["rc_freeze_script"] = (
        ROOT / "scripts" / "run_robot_rc_freeze.sh"
    ).is_file()
    checks["rc_freeze_doc"] = (
        ROOT / "docs" / "robot" / "34-Software-RC-Freeze.md"
    ).is_file()
    checks["liveness_harness_module"] = (
        ROBOT / "itsme_plugins" / "liveness_harness.py"
    ).is_file()
    try:
        from itsme_plugins.liveness_harness import self_test as liveness_self_test  # noqa: WPS433

        checks["liveness_harness_ok"] = bool(liveness_self_test().get("ok"))
    except Exception:
        checks["liveness_harness_ok"] = False
    checks["protocol_sample_module"] = (
        ROBOT / "itsme_plugins" / "protocol_sample.py"
    ).is_file()
    checks["protocol_sample_script"] = (
        ROOT / "scripts" / "run_robot_protocol_sample.sh"
    ).is_file()
    checks["protocol_sample_doc"] = (
        ROOT / "docs" / "robot" / "39-Protocol-Sample.md"
    ).is_file()
    try:
        import sys as _sys2

        _robot2 = str(ROOT / "benchmarks" / "robot")
        if _robot2 not in _sys2.path:
            _sys2.path.insert(0, _robot2)
        from itsme_plugins.protocol_sample import run_sample as protocol_sample_fn  # noqa: WPS433
        from itsme_plugins.protocol_sample import write_artifacts as protocol_sample_write  # noqa: WPS433

        ps_rep = protocol_sample_fn()
        protocol_sample_write(ps_rep)
        checks["protocol_sample_ok"] = bool(ps_rep.get("ok"))
        checks["protocol_sample_fairness_ok"] = bool((ps_rep.get("fairness") or {}).get("ok"))
        checks["protocol_sample_liveness_ok"] = bool((ps_rep.get("liveness") or {}).get("ok"))
    except Exception:
        checks["protocol_sample_ok"] = False
        checks["protocol_sample_fairness_ok"] = False
        checks["protocol_sample_liveness_ok"] = False
    checks["lab_env_probe_module"] = (AUTO / "lab_env_probe.py").is_file()
    checks["lab_env_probe_script"] = (
        ROOT / "scripts" / "run_robot_lab_env_probe.sh"
    ).is_file()
    checks["lab_env_probe_doc"] = (
        ROOT / "docs" / "robot" / "35-Lab-Env-Probe.md"
    ).is_file()
    checks["trip_chain_migration_doc"] = (
        ROOT / "docs" / "robot" / "36-TripChain-Migration-Notes.md"
    ).is_file()
    checks["trip_chain_audit_module"] = (AUTO / "trip_chain_audit.py").is_file()
    checks["trip_chain_audit_doc"] = (
        ROOT / "docs" / "robot" / "40-TripChain-DualWrite-Audit.md"
    ).is_file()
    try:
        from trip_chain_audit import audit as trip_chain_audit_fn  # noqa: WPS433
        from trip_chain_audit import write_artifacts as trip_chain_write  # noqa: WPS433

        tc_rep = trip_chain_audit_fn()
        trip_chain_write(tc_rep)
        checks["trip_chain_dual_write_audit_ok"] = bool(tc_rep.get("ok"))
        checks["trip_chain_column_not_dropped"] = not bool(tc_rep.get("drop_executed"))
    except Exception:
        checks["trip_chain_dual_write_audit_ok"] = False
        checks["trip_chain_column_not_dropped"] = False
    checks["effectiveness_module"] = (AUTO / "effectiveness.py").is_file()
    checks["effectiveness_script"] = (
        ROOT / "scripts" / "run_robot_effectiveness.sh"
    ).is_file()
    checks["effectiveness_doc"] = (
        ROOT / "docs" / "robot" / "41-Memory-Effectiveness.md"
    ).is_file()
    checks["lab_path_dryrun_module"] = (AUTO / "lab_path_dryrun.py").is_file()
    checks["lab_path_dryrun_script"] = (
        ROOT / "scripts" / "run_robot_lab_path_dryrun.sh"
    ).is_file()
    checks["lab_path_dryrun_doc"] = (
        ROOT / "docs" / "robot" / "42-Lab-Path-DryRun.md"
    ).is_file()
    checks["layout_fixtures_generator"] = (
        ROBOT / "generate_faceid_layout_fixtures.py"
    ).is_file()
    checks["ci_local_script"] = (
        ROOT / "scripts" / "run_robot_ci_local.sh"
    ).is_file()
    checks["ci_hardening_doc"] = (
        ROOT / "docs" / "robot" / "43-CI-and-RC-Hardening.md"
    ).is_file()
    checks["full_auto_module"] = (AUTO / "full_auto_test.py").is_file()
    checks["full_auto_script"] = (
        ROOT / "scripts" / "run_robot_full_auto_test.sh"
    ).is_file()
    checks["full_auto_doc"] = (
        ROOT / "docs" / "robot" / "44-Full-Auto-Test.md"
    ).is_file()
    checks["lab_defaults_json"] = (
        ROBOT / "datasets" / "lab_defaults.json"
    ).is_file()
    checks["lab_defaults_doc"] = (
        ROOT / "docs" / "robot" / "45-Lab-Defaults-Decision.md"
    ).is_file()
    checks["lab_bootstrap_module"] = (AUTO / "lab_bootstrap.py").is_file()
    checks["lab_fetch_module"] = (AUTO / "lab_fetch.py").is_file()
    checks["lab_bootstrap_script"] = (
        ROOT / "scripts" / "run_robot_lab_bootstrap.sh"
    ).is_file()
    checks["lab_fetch_script"] = (
        ROOT / "scripts" / "lab_fetch_faceid_datasets.sh"
    ).is_file()
    checks["lab_apply_defaults_script"] = (
        ROOT / "scripts" / "lab_apply_defaults.sh"
    ).is_file()
    checks["fetch_manifest_json"] = (
        ROBOT / "datasets" / "fetch_manifest.json"
    ).is_file()
    checks["lab_bootstrap_doc"] = (
        ROOT / "docs" / "robot" / "46-Lab-Bootstrap.md"
    ).is_file()
    try:
        from lab_defaults import load as lab_defaults_load  # noqa: WPS433
        from lab_defaults import render_md as lab_defaults_md  # noqa: WPS433

        ld = lab_defaults_load()
        checks["lab_defaults_ok"] = (
            ld.get("face_datasets", {}).get("primary", {}).get("id") == "digiface1m"
            and ld.get("trip_chain_drop", {}).get("execute_drop_now") is False
            and "native_ctypes" in str(ld.get("vendor_sdk", {}).get("default_backend", ""))
            and ld.get("self_hosted_l5", {}).get("execute_now") is False
        )
        (OUT_DIR / "LAB_DEFAULTS.md").write_text(lab_defaults_md(ld), encoding="utf-8")
    except Exception:
        checks["lab_defaults_ok"] = False
    checks["ci_workflow_present"] = (
        ROOT / ".github" / "workflows" / "robot-memstone.yml"
    ).is_file()
    try:
        wf = (ROOT / ".github" / "workflows" / "robot-memstone.yml").read_text(encoding="utf-8")
        checks["ci_workflow_lab_path"] = "lab_path" in wf or "full_auto" in wf
        checks["ci_workflow_full_auto"] = "run_robot_full_auto_test" in wf or "full-auto" in wf
        checks["ci_workflow_dryrun_job"] = "DRY_RUN" in wf or "full_auto" in wf
    except OSError:
        checks["ci_workflow_lab_path"] = False
        checks["ci_workflow_full_auto"] = False
        checks["ci_workflow_dryrun_job"] = False
    try:
        from lab_path_dryrun import run_dryrun as lab_path_dryrun_fn  # noqa: WPS433
        from lab_path_dryrun import write_artifacts as lab_path_write  # noqa: WPS433

        lp = lab_path_dryrun_fn(skip_subprocess=True)
        lab_path_write(lp)
        checks["lab_path_dryrun_ok"] = bool(lp.get("ok"))
        checks["lab_path_external_open_set"] = any(
            i.get("id") == "external_open_set" and i.get("ok") for i in (lp.get("items") or [])
        )
    except Exception:
        checks["lab_path_dryrun_ok"] = False
        checks["lab_path_external_open_set"] = False
    # effectiveness_ok is filled after full stages in main(); presence checks here
    checks["live_smoke_script"] = (
        ROOT / "scripts" / "run_robot_live_smoke.sh"
    ).is_file()
    checks["live_smoke_doc"] = (
        ROOT / "docs" / "robot" / "37-Local-Live-Smoke.md"
    ).is_file()
    # live_smoke_artifact is optional offline — produced by ./scripts/run_robot_live_smoke.sh
    checks["faceid_inventory_module"] = (
        ROOT / "benchmarks" / "robot" / "itsme_plugins" / "faceid_inventory.py"
    ).is_file()
    checks["faceid_inventory_script"] = (
        ROOT / "scripts" / "run_robot_faceid_inventory.sh"
    ).is_file()
    checks["faceid_inventory_doc"] = (
        ROOT / "docs" / "robot" / "38-FaceID-Dataset-Inventory.md"
    ).is_file()
    try:
        import sys as _sys

        _robot = str(ROOT / "benchmarks" / "robot")
        if _robot not in _sys.path:
            _sys.path.insert(0, _robot)
        from itsme_plugins.faceid_inventory import inventory as faceid_inventory_fn  # noqa: WPS433
        from itsme_plugins.faceid_inventory import write_artifacts as faceid_inv_write  # noqa: WPS433

        inv_rep = faceid_inventory_fn()
        faceid_inv_write(inv_rep)
        checks["faceid_inventory_ok"] = bool(inv_rep.get("ok")) and (
            bool(inv_rep.get("synthetic_ok")) or int(inv_rep.get("n_datasets_ok") or 0) >= 1
        )
        checks["faceid_inventory_liveness_soft"] = bool(inv_rep.get("liveness_ok"))
    except Exception:
        checks["faceid_inventory_ok"] = False
        checks["faceid_inventory_liveness_soft"] = False
    try:
        from lab_env_probe import probe as lab_env_probe_fn  # noqa: WPS433

        lab_rep = lab_env_probe_fn()
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        (OUT_DIR / "lab_env_probe.json").write_text(
            json.dumps(lab_rep, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
        from lab_env_probe import render_md as lab_env_render  # noqa: WPS433

        (OUT_DIR / "LAB_ENV_REPORT.md").write_text(lab_env_render(lab_rep), encoding="utf-8")
        checks["lab_env_probe_ok"] = bool(lab_rep.get("ok")) and int(lab_rep.get("n_checks") or 0) >= 8
    except Exception:
        checks["lab_env_probe_ok"] = False
    checks["ros_ws_setup_script"] = (
        ROOT / "scripts" / "setup_neuromem_ros_ws.sh"
    ).is_file()
    if ros_node.is_file():
        import subprocess

        cp = subprocess.run(
            [
                sys.executable,
                str(ros_node),
                "--mock",
                "--ticks",
                "3",
            ],
            cwd=str(ROOT),
            capture_output=True,
            text=True,
            timeout=30,
        )
        checks["ros2_bridge_mock_ok"] = cp.returncode == 0
    else:
        checks["ros2_bridge_mock_ok"] = False
    persist_rco = build_rco(
        context_id="persist_probe",
        session_id="s_persist",
        user_id="alice",
        raw_text="probe",
        persist_memory=False,
    )
    checks["persist_memory_field"] = persist_rco.get("persist_memory") is False
    checks["memory_persist_nested"] = (persist_rco.get("memory") or {}).get("persist") is False

    # Round24: PRD user-story coverage + RM acceptance matrix
    try:
        from rm_acceptance import build_matrix, render_markdown  # noqa: WPS433

        matrix = build_matrix(checks)
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        (OUT_DIR / "RM_ACCEPTANCE.md").write_text(
            render_markdown(matrix), encoding="utf-8"
        )
        checks["prd_story_coverage_ok"] = bool(matrix.get("stories", {}).get("ok"))
        checks["rm_acceptance_ok"] = bool(matrix.get("ok")) and not matrix.get("p0_gaps")
        checks["rm_acceptance_report"] = (OUT_DIR / "RM_ACCEPTANCE.md").is_file()
    except Exception:
        checks["prd_story_coverage_ok"] = False
        checks["rm_acceptance_ok"] = False
        checks["rm_acceptance_report"] = False

    return {"passed": all(checks.values()), "checks": checks, "rco_errors": errors}


def stage_agent_harness(gates: Dict[str, Any]) -> Dict[str, Any]:
    offline = run_offline_suite()
    ag = gates.get("agent_harness", {})
    min_sc = int(ag.get("min_scenarios", 3))
    count_ok = int(offline.get("scenario_count") or 0) >= min_sc
    require_dp = bool(ag.get("require_decision_path_asserts", False))
    dp_ok = True
    if require_dp:
        from dialogue_agent import SCENARIO_DIR, load_scenarios

        dp_ok = False
        for doc in load_scenarios(SCENARIO_DIR):
            for turn in doc.get("turns") or []:
                if (turn.get("expect") or {}).get("decision_path_in"):
                    dp_ok = True
                    break
            if dp_ok:
                break
    passed = bool(offline.get("passed")) and count_ok and dp_ok
    return {
        "passed": passed,
        "count_ok": count_ok,
        "min_scenarios": min_sc,
        "decision_path_asserts_ok": dp_ok,
        "offline": offline,
    }


def stage_sim_hil(gates: Dict[str, Any]) -> Dict[str, Any]:
    offline = run_sim_hil_offline()
    sh = gates.get("sim_hil", {})
    min_m = int(sh.get("min_missions", 1))
    count_ok = int(offline.get("mission_count") or 0) >= min_m
    passed = bool(offline.get("passed")) and count_ok
    return {
        "passed": passed,
        "count_ok": count_ok,
        "min_missions": min_m,
        "offline": offline,
    }


def stage_scale_retrieval(gates: Dict[str, Any], endpoint: str) -> Dict[str, Any]:
    sr = gates.get("scale_retrieval") or {}
    if not sr.get("enabled", True):
        return {"passed": True, "skipped": True, "reason": "scale_retrieval disabled"}
    min_hit = float(sr.get("min_hit_rate", 0.55))
    max_sess = int(sr.get("max_sessions_per_suite", 12))
    allow_fb = bool(sr.get("allow_fallback", True))
    try:
        probe = run_scale_retrieval_probe(
            endpoint=endpoint,
            allow_fallback=allow_fb,
            max_sessions_per_suite=max_sess,
            min_hit_rate=min_hit,
            out_dir=OUT_DIR,
        )
    except Exception as exc:  # noqa: BLE001
        return {
            "passed": False,
            "error": str(exc),
            "min_hit_rate": min_hit,
        }
    return {
        "passed": bool(probe.get("passed")),
        "hit_at_1": probe.get("hit_at_1"),
        "correct": probe.get("correct"),
        "total": probe.get("total"),
        "min_hit_rate": min_hit,
        "elapsed_sec": probe.get("elapsed_sec"),
        "suites": probe.get("suites"),
        "report_json": str(OUT_DIR / "SCALE_RETRIEVAL.json"),
        "report_md": str(OUT_DIR / "SCALE_RETRIEVAL.md"),
    }


def stage_lint(gates: Dict[str, Any]) -> Dict[str, Any]:
    ok, stats = lint_dir(DATA_DIR)
    off = gates.get("offline", {})
    scale_ok = True
    live_skip_ok = True
    scale_files = [
        "large_scale_home_memory.json",
        "opensource_locomo_adapt.json",
        "opensource_alfred_adapt.json",
        "opensource_personamem_adapt.json",
        "opensource_teach_adapt.json",
    ]
    if off.get("require_scale_pack"):
        scale_ok = all((DATA_DIR / name).is_file() for name in scale_files)
    if off.get("require_live_skip_on_scale_pack"):
        for name in scale_files:
            path = DATA_DIR / name
            if not path.is_file():
                live_skip_ok = False
                break
            try:
                data = json.loads(path.read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError):
                live_skip_ok = False
                break
            if not data.get("live_skip"):
                live_skip_ok = False
                break
    quadruped_ok = True
    if off.get("require_quadruped_suite"):
        qpath = DATA_DIR / "quadruped_patrol_memory.json"
        if not qpath.is_file():
            quadruped_ok = False
        else:
            try:
                qdata = json.loads(qpath.read_text(encoding="utf-8"))
                quadruped_ok = qdata.get("form_factor") == "quadruped"
            except (OSError, json.JSONDecodeError):
                quadruped_ok = False
    gate_ok = (
        ok
        and stats["files"] >= int(off.get("min_fixture_suites", 1))
        and stats["total_queries"] >= int(off.get("min_total_queries", 1))
        and stats["total_events"] >= int(off.get("min_total_events", 1))
        and scale_ok
        and live_skip_ok
        and quadruped_ok
    )
    return {
        "passed": gate_ok,
        "lint_ok": ok,
        "stats": stats,
        "scale_pack_ok": scale_ok,
        "live_skip_ok": live_skip_ok,
        "quadruped_ok": quadruped_ok,
        "thresholds": {
            "min_fixture_suites": off.get("min_fixture_suites"),
            "min_total_queries": off.get("min_total_queries"),
            "min_total_events": off.get("min_total_events"),
            "require_scale_pack": off.get("require_scale_pack"),
            "require_live_skip_on_scale_pack": off.get("require_live_skip_on_scale_pack"),
            "require_quadruped_suite": off.get("require_quadruped_suite"),
        },
    }


def stage_live(endpoint: str, disable_fallback: bool, gates: Dict[str, Any]) -> Dict[str, Any]:
    host, port_s = endpoint.split(":")
    if not port_open(host, int(port_s)):
        return {"passed": True, "skipped": True, "reason": f"no listener on {endpoint}"}

    from neuromem_client import NeuroMemClient
    from robot_adapter import RobotMemStoneAdapter

    client = NeuroMemClient(endpoint=endpoint, allow_fallback=not disable_fallback)
    adapter = RobotMemStoneAdapter(client)
    suites: Dict[str, Any] = {}
    total_created = 0
    total_events = 0
    for path in sorted(DATA_DIR.glob("*.json")):
        dataset = json.loads(path.read_text(encoding="utf-8"))
        # Thousand-scale / opensource adapt suites are lint+offline only.
        if dataset.get("live_skip"):
            continue
        result = adapter.run_suite(dataset)
        suites[path.name] = result
        for s in result.get("sessions") or []:
            total_created += int(s.get("emus_created") or 0)
            # approximate events from details length is wrong; recount from dataset
        for session in dataset.get("sessions") or []:
            total_events += len(session.get("events") or [])
            total_events += len(session.get("guest_events") or [])

    agent_live = run_live_suite(client)
    sim_hil_live = run_sim_hil_live(client)
    client.close()

    scores = [float(v.get("overall_score") or 0.0) for v in suites.values()]
    mean = sum(scores) / max(len(scores), 1)
    live_gates = gates.get("live", {})
    ratio = (total_created / total_events) if total_events else 0.0
    require_agent = bool(live_gates.get("require_agent_harness", True))
    require_hil = bool(live_gates.get("require_sim_hil", True))
    agent_ok = bool(agent_live.get("passed")) if require_agent else True
    hil_ok = bool(sim_hil_live.get("passed")) if require_hil else True
    passed = (
        mean >= float(live_gates.get("min_mean_score", 0.0))
        and ratio >= float(live_gates.get("min_emus_created_ratio", 0.0))
        and agent_ok
        and hil_ok
    )
    return {
        "passed": passed,
        "skipped": False,
        "endpoint": endpoint,
        "disable_fallback": disable_fallback,
        "mean_score": mean,
        "emus_created": total_created,
        "events": total_events,
        "emus_created_ratio": ratio,
        "suites": suites,
        "agent_harness": agent_live,
        "agent_harness_passed": agent_ok,
        "sim_hil": sim_hil_live,
        "sim_hil_passed": hil_ok,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Robot MemStone automock platform")
    parser.add_argument("--endpoint", default="localhost:50051")
    parser.add_argument("--offline-only", action="store_true")
    parser.add_argument("--live", action="store_true", help="Require live stage (fail if no server)")
    parser.add_argument("--allow-fallback", action="store_true")
    parser.add_argument("--scale", type=int, default=1)
    parser.add_argument("--output-dir", type=Path, default=OUT_DIR)
    args = parser.parse_args()

    gates = load_gates()
    cases: List[Dict[str, Any]] = []
    report: Dict[str, Any] = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "platform": "robot-automock",
        "fusion_doc": "docs/robot/18-OpenSource-Memory-Fusion.md",
        "stages": {},
    }

    gen = stage_generate(args.scale)
    report["stages"]["generate"] = gen
    cases.append({"name": "generate_datasets", "passed": gen["passed"], "message": str(gen)})

    contracts = stage_contracts()
    report["stages"]["contracts"] = contracts
    cases.append(
        {
            "name": "rco_uco_contracts",
            "passed": contracts["passed"],
            "message": json.dumps(contracts.get("checks"), ensure_ascii=False),
        }
    )

    lint = stage_lint(gates)
    report["stages"]["dataset_lint"] = lint
    cases.append(
        {
            "name": "dataset_lint_gates",
            "passed": lint["passed"],
            "message": json.dumps(lint.get("stats"), ensure_ascii=False),
        }
    )

    agent = stage_agent_harness(gates)
    report["stages"]["agent_harness"] = agent
    cases.append(
        {
            "name": "dialogue_agent_harness",
            "passed": agent["passed"],
            "message": json.dumps(
                {
                    "scenario_count": (agent.get("offline") or {}).get("scenario_count"),
                    "min_scenarios": agent.get("min_scenarios"),
                },
                ensure_ascii=False,
            ),
        }
    )

    hil = stage_sim_hil(gates)
    report["stages"]["sim_hil"] = hil
    cases.append(
        {
            "name": "sim_hil_missions",
            "passed": hil["passed"],
            "message": json.dumps(
                {
                    "mission_count": (hil.get("offline") or {}).get("mission_count"),
                    "min_missions": hil.get("min_missions"),
                },
                ensure_ascii=False,
            ),
        }
    )

    scale_ret = stage_scale_retrieval(gates, args.endpoint)
    report["stages"]["scale_retrieval"] = scale_ret
    cases.append(
        {
            "name": "scale_retrieval_probe",
            "passed": scale_ret["passed"],
            "message": json.dumps(
                {
                    "hit_at_1": scale_ret.get("hit_at_1"),
                    "min_hit_rate": scale_ret.get("min_hit_rate"),
                    "total": scale_ret.get("total"),
                },
                ensure_ascii=False,
            ),
        }
    )
    # Refresh contracts check once report file exists
    if (OUT_DIR / "SCALE_RETRIEVAL.json").is_file():
        contracts.setdefault("checks", {})["scale_retrieval_report"] = True
        contracts["passed"] = all(bool(v) for v in contracts["checks"].values())

    offline_ok = (
        gen["passed"]
        and contracts["passed"]
        and lint["passed"]
        and agent["passed"]
        and hil["passed"]
        and scale_ret["passed"]
    )
    report["offline_passed"] = offline_ok

    if not args.offline_only:
        live = stage_live(args.endpoint, disable_fallback=not args.allow_fallback, gates=gates)
        report["stages"]["live"] = live
        if live.get("skipped"):
            cases.append(
                {
                    "name": "live_grpc",
                    "passed": not args.live,
                    "message": live.get("reason", "skipped"),
                }
            )
            if args.live:
                offline_ok = False
        else:
            cases.append(
                {
                    "name": "live_grpc",
                    "passed": live.get("passed", False),
                    "message": f"mean={live.get('mean_score')} ratio={live.get('emus_created_ratio')}",
                }
            )
            if not live.get("passed"):
                offline_ok = False

    report["passed"] = offline_ok
    args.output_dir.mkdir(parents=True, exist_ok=True)
    json_path = args.output_dir / "automock_report.json"
    junit_path = args.output_dir / "junit.xml"
    json_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    write_junit(junit_path, "robot-automock", cases)

    # Scorecard after report is on disk (reads automock_report.json + optional LIVE_SMOKE)
    try:
        from effectiveness import build as effectiveness_build  # noqa: WPS433
        from effectiveness import write_artifacts as effectiveness_write  # noqa: WPS433

        eff = effectiveness_build(report)
        effectiveness_write(eff)
        report["effectiveness"] = {
            "verdict": eff.get("verdict"),
            "ok": eff.get("ok"),
            "software_effective": eff.get("software_effective"),
            "live_soft_evidence": eff.get("live_soft_evidence"),
        }
        json_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
        # Keep contract presence checks; runtime ok recorded for software_ready
        contracts_checks = (report.get("stages") or {}).get("contracts", {}).get("checks") or {}
        contracts_checks["effectiveness_ok"] = bool(eff.get("ok"))
        contracts_checks["effectiveness_software"] = bool(eff.get("software_effective"))
    except Exception as exc:  # noqa: BLE001
        report["effectiveness"] = {"ok": False, "error": str(exc)}
        json_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")

    print(json.dumps(report, ensure_ascii=False, indent=2))
    print(f"\nWrote {json_path}")
    print(f"Wrote {junit_path}")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
