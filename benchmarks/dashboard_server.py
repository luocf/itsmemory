"""
NeuroMem-AI Runtime Dashboard Server

FastAPI + WebSocket server for real-time benchmark visualization.
Serves the dashboard HTML and streams benchmark progress via WebSocket.
"""

import asyncio
import json
import logging
import os
import sys
from datetime import datetime
from pathlib import Path
from typing import Dict, Any, AsyncGenerator, Set

# FastAPI imports
from fastapi import FastAPI, WebSocket, WebSocketDisconnect, BackgroundTasks
from fastapi.responses import HTMLResponse, FileResponse, JSONResponse
from fastapi.staticfiles import StaticFiles
import uvicorn
import threading

logger = logging.getLogger("neuromem.benchmark.dashboard")

app = FastAPI(title="NeuroMem-AI Runtime Dashboard")

# Store connected WebSocket clients
connected_clients: Set[WebSocket] = set()

# Store latest benchmark results
latest_results: Dict[str, Any] = {}
latest_persona: Dict[str, Any] = {}
# Generation counter — incremented each time a new benchmark run starts.
# Clients use this to detect stale data and clear their UI.
run_generation: int = 0

# HTML file path
HTML_PATH = Path(__file__).parent / "dashboard.html"

@app.get("/")
async def get_dashboard():
    """Serve the dashboard HTML page."""
    if HTML_PATH.exists():
        return FileResponse(HTML_PATH)
    return HTMLResponse("<h1>Dashboard HTML not found</h1><p>Run: python run_benchmarks.py --generate-dashboard</p>")

@app.get("/api/results")
async def get_results():
    """Get latest benchmark results."""
    return latest_results

@app.get("/api/persona")
async def get_persona():
    """Get latest persona profile."""
    return latest_persona

@app.post("/api/progress")
async def update_progress(data: Dict[str, Any]):
    """Update progress from external benchmark runner."""
    suite = data.get("suite")
    progress = data.get("progress")
    if suite is not None and progress is not None:
        msg: Dict[str, Any] = {
            "type": "progress",
            "suite": suite,
            "progress": progress,
        }
        if data.get("message") is not None:
            msg["message"] = data["message"]
        asyncio.create_task(broadcast_message(msg))
    return {"status": "ok"}

@app.post("/api/result")
async def update_result(data: Dict[str, Any]):
    """Update result from external benchmark runner."""
    suite = data.get("suite")
    result_data = data.get("data")
    if suite and result_data:
        latest_results[suite] = result_data
        asyncio.create_task(broadcast_message({
            "type": "suite_complete",
            "suite": suite,
            "data": result_data
        }))
    return {"status": "ok"}

@app.post("/api/retrieval")
async def update_retrieval(data: Dict[str, Any]):
    """Update retrieval detail from external benchmark runner."""
    suite = data.get("suite")
    retrieval_data = data.get("data")
    if suite and retrieval_data:
        asyncio.create_task(broadcast_message({
            "type": "retrieval",
            "suite": suite,
            "data": retrieval_data
        }))
    return {"status": "ok"}

@app.post("/api/persona")
async def update_persona(data: Dict[str, Any]):
    """Update persona profile from external benchmark runner."""
    global latest_persona
    latest_persona = data
    asyncio.create_task(broadcast_message({
        "type": "persona",
        "data": data
    }))
    return {"status": "ok"}

@app.post("/api/summary")
async def update_summary(data: Dict[str, Any]):
    """Update summary from external benchmark runner."""
    asyncio.create_task(broadcast_message({
        "type": "summary",
        "data": data
    }))
    return {"status": "ok"}

@app.post("/api/graph_audit")
async def update_graph_audit(data: Dict[str, Any]):
    """P3: stream entity graph consolidation / contradiction audit events."""
    events = data.get("events", [])
    if events:
        asyncio.create_task(broadcast_message({
            "type": "graph_audit",
            "events": events,
        }))
    return {"status": "ok", "count": len(events)}

@app.post("/api/reset")
async def reset_state():
    """Clear all stored benchmark state so the next page load starts fresh."""
    global latest_results, latest_persona, run_generation
    latest_results = {}
    latest_persona = {}
    run_generation += 1
    logger.info("Dashboard state reset (generation=%d)", run_generation)
    # Notify all connected clients to clear their UI
    asyncio.create_task(broadcast_message({
        "type": "reset",
        "generation": run_generation
    }))
    return {"status": "ok", "generation": run_generation}

@app.post("/api/run-benchmark")
async def run_benchmark(background_tasks: BackgroundTasks):
    """Trigger benchmark run in background."""
    try:
        # Import here to avoid circular import
        # Try to import from enhanced benchmarks first, fallback to old benchmarks
        try:
            from run_enhanced_benchmarks import set_progress_callback, set_retrieval_callback, main as enhanced_main
            use_enhanced = True
            main_func = enhanced_main
        except ImportError:
            try:
                from run_benchmarks import set_progress_callback, set_retrieval_callback, main
                use_enhanced = False
                main_func = main
            except ImportError:
                raise ImportError("Neither run_enhanced_benchmarks nor run_benchmarks found")
        
        # Get the current event loop to schedule callbacks
        loop = asyncio.get_event_loop()
        
        # Set callbacks that schedule async tasks on the event loop
        def progress_callback(msg):
            asyncio.run_coroutine_threadsafe(broadcast_message(msg), loop)
        
        def retrieval_callback(suite, data):
            asyncio.run_coroutine_threadsafe(broadcast_message({
                "type": "retrieval",
                "suite": suite,
                "data": data
            }), loop)
        
        set_progress_callback(progress_callback)
        set_retrieval_callback(retrieval_callback)
        
        # Clear stale data from previous runs before starting
        latest_results.clear()
        latest_persona.clear()
        run_generation += 1
        logger.info("Cleared stale dashboard state before new run (generation=%d)", run_generation)
        await broadcast_message({"type": "reset", "generation": run_generation})
        
        # Run in background thread
        def run_in_thread():
            import sys
            original_argv = sys.argv
            try:
                # Use appropriate script name and arguments based on which runner is available
                script_name = "run_enhanced_benchmarks.py" if use_enhanced else "run_benchmarks.py"
                sys.argv = [
                    script_name,
                    "--endpoint", "localhost:50051",
                    "--data-dir", "../data/benchmarks",
                    "--output-dir", "./benchmark_results",
                ]
                logger.info("Starting benchmark run in background thread using %s...", script_name)
                main_func()
                logger.info("Benchmark run completed")
            except Exception as e:
                logger.error("Benchmark run failed: %s", e)
                # Send error message to clients
                asyncio.run_coroutine_threadsafe(broadcast_message({
                    "type": "error",
                    "message": str(e)
                }), loop)
            finally:
                sys.argv = original_argv
        
        thread = threading.Thread(target=run_in_thread, daemon=True)
        thread.start()
        
        return JSONResponse({"status": "started", "message": "Benchmark started"})
    except Exception as e:
        logger.error("Failed to start benchmark: %s", e)
        return JSONResponse({"status": "error", "message": str(e)}, status_code=500)

@app.websocket("/ws/benchmark")
async def benchmark_websocket(websocket: WebSocket):
    """WebSocket endpoint for real-time benchmark progress."""
    await websocket.accept()
    connected_clients.add(websocket)
    logger.info("Client connected. Total clients: %d", len(connected_clients))
    
    try:
        # Send current generation so the client can detect stale local state.
        # Only push stored results/persona if they belong to the current run
        # (i.e. latest_results is non-empty, meaning a run has produced data
        # in this server session).
        await websocket.send_json({"type": "generation", "generation": run_generation})
        if latest_results:
            await websocket.send_json({"type": "full_state", "data": latest_results})
        if latest_persona:
            await websocket.send_json({"type": "persona", "data": latest_persona})
        
        # Keep connection alive and handle incoming messages
        while True:
            data = await websocket.receive_text()
            msg = json.loads(data)
            
            if msg.get("type") == "ping":
                await websocket.send_json({"type": "pong"})
            else:
                # 外部 benchmark 客户端通过 WebSocket 推送时，中继给浏览器端
                await broadcast_message(msg)
                
    except WebSocketDisconnect:
        connected_clients.remove(websocket)
        logger.info("Client disconnected. Total clients: %d", len(connected_clients))
    except Exception as e:
        logger.error("WebSocket error: %s", e)
        if websocket in connected_clients:
            connected_clients.remove(websocket)

async def broadcast_message(message: dict):
    """Broadcast a message to all connected clients."""
    if not connected_clients:
        return
    
    # Create a copy of clients to avoid iteration issues
    clients = list(connected_clients)
    disconnected = []
    
    for client in clients:
        try:
            await client.send_json(message)
        except Exception:
            disconnected.append(client)
    
    # Remove disconnected clients
    for client in disconnected:
        connected_clients.discard(client)
        logger.info("Removed disconnected client")

async def stream_benchmark_progress(progress_gen: AsyncGenerator[Dict[str, Any], None]):
    """Stream benchmark progress to all connected clients."""
    async for progress in progress_gen:
        await broadcast_message(progress)

def update_results(suite_name: str, results: Dict[str, Any]):
    """Update stored results and broadcast to clients."""
    global latest_results
    latest_results[suite_name] = results
    asyncio.create_task(broadcast_message({
        "type": "suite_complete",
        "suite": suite_name,
        "data": results
    }))

def update_persona(persona_data: Dict[str, Any]):
    """Update persona profile and broadcast to clients."""
    global latest_persona
    latest_persona = persona_data
    asyncio.create_task(broadcast_message({
        "type": "persona",
        "data": persona_data
    }))

def run_dashboard(host: str = "0.0.0.0", port: int = 8000):
    """Run the dashboard server."""
    # Uvicorn 需要 websockets（或 wsproto）才能处理 /ws/*；否则浏览器会看到 404 / Unsupported upgrade
    try:
        import websockets  # noqa: F401
    except ImportError:
        logger.error(
            "未安装 websockets，看板 WebSocket 不可用。请执行: pip install websockets  "
            "或 pip install -r requirements.txt（含 uvicorn[standard]）"
        )
        sys.exit(1)

    logger.info("Starting Dashboard Server on http://%s:%d", host, port)
    uvicorn.run(app, host=host, port=port, log_level="info")

if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description="NeuroMem-AI Runtime Dashboard Server")
    parser.add_argument("--host", default="0.0.0.0", help="Host to bind to")
    parser.add_argument("--port", type=int, default=8000, help="Port to bind to")
    args = parser.parse_args()
    run_dashboard(args.host, args.port)
