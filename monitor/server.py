"""Local JSON receiver and live dashboard for a single game world.

Run: python monitor/server.py
"""

from __future__ import annotations

import argparse
import json
import queue
import threading
import webbrowser
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit


ROOT = Path(__file__).resolve().parent
DIST = ROOT / "dist"
MAX_BODY = 1024 * 1024
MAX_EVENTS = 80


def now_iso() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def empty_world() -> dict:
    return {"id": "world-1", "name": "네레이드 월드", "status": "unknown", "villages": []}


def require_id(item: object, label: str) -> str:
    if not isinstance(item, dict) or not isinstance(item.get("id"), str) or not item["id"].strip():
        raise ValueError(f"{label}.id는 비어 있지 않은 문자열이어야 합니다.")
    return item["id"]


class WorldStore:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.world = empty_world()
        self.events: list[dict] = []
        self.updated_at: str | None = None
        self.subscribers: set[queue.Queue] = set()

    def snapshot(self) -> dict:
        with self.lock:
            return self._snapshot()

    def _snapshot(self) -> dict:
        return {"world": self.world, "events": self.events, "updated_at": self.updated_at}

    def subscribe(self) -> queue.Queue:
        subscriber: queue.Queue = queue.Queue(maxsize=4)
        with self.lock:
            self.subscribers.add(subscriber)
            subscriber.put_nowait(self._snapshot())
        return subscriber

    def unsubscribe(self, subscriber: queue.Queue) -> None:
        with self.lock:
            self.subscribers.discard(subscriber)

    def apply(self, message: object) -> dict:
        if not isinstance(message, dict):
            raise ValueError("JSON 최상위 값은 객체여야 합니다.")
        kind = message.get("type")
        if kind not in {"world_snapshot", "stage_update", "village_update", "npc_update", "mob_update", "npc_remove", "mob_remove"}:
            raise ValueError("지원하지 않는 type입니다.")

        with self.lock:
            # Work on a copy so invalid messages cannot partially change state.
            world = json.loads(json.dumps(self.world, ensure_ascii=False))
            villages = world["villages"]
            stages = world.setdefault("stages", [])
            village_name = "전체 월드"
            subject = ""
            record_event = True

            if kind == "world_snapshot":
                incoming = message.get("world")
                require_id(incoming, "world")
                if not isinstance(incoming.get("villages"), list):
                    raise ValueError("world.villages는 배열이어야 합니다.")
                for village in incoming["villages"]:
                    require_id(village, "village")
                    self._check_entities(village)
                if "stages" in incoming:
                    if not isinstance(incoming["stages"], list):
                        raise ValueError("world.stages는 배열이어야 합니다.")
                    for stage in incoming["stages"]:
                        require_id(stage, "stage")
                        self._check_entities(stage)
                previous_stage = self.world.get("active_stage_id")
                previous_world = self.world.get("id")
                if previous_world != incoming["id"]:
                    self.events = []
                elif previous_stage is not None and previous_stage == incoming.get("active_stage_id"):
                    record_event = False
                world = incoming
                active = next((stage for stage in world.get("stages", []) if stage["id"] == world.get("active_stage_id")), None)
                subject = f"{active.get('name', active['id'])} 상태 동기화" if active else f"{len(world['villages'])}개 마을 동기화"
            else:
                village_id = message.get("village_id")
                if kind == "stage_update":
                    stage = message.get("stage")
                    stage_id = require_id(stage, "stage")
                    self._check_entities(stage)
                    self._upsert(stages, stage)
                    village_name = stage.get("name", stage_id)
                    subject = "바다 스테이지 갱신"
                elif kind == "village_update":
                    village = message.get("village")
                    village_id = require_id(village, "village")
                    self._check_entities(village)
                    self._upsert(villages, village)
                    village_name = village.get("name", village_id)
                    subject = "마을 상태 갱신"
                else:
                    stage_id = message.get("stage_id")
                    if isinstance(village_id, str) and village_id:
                        area = next((v for v in villages if v.get("id") == village_id), None)
                        if area is None:
                            raise ValueError(f"존재하지 않는 마을: {village_id}")
                    elif isinstance(stage_id, str) and stage_id:
                        area = next((s for s in stages if s.get("id") == stage_id), None)
                        if area is None:
                            raise ValueError(f"존재하지 않는 스테이지: {stage_id}")
                    else:
                        raise ValueError("village_id 또는 stage_id가 필요합니다.")
                    village_name = area.get("name", village_id or stage_id)
                    entity_type = "npc" if kind.startswith("npc") else "mob"
                    collection = area.setdefault("npcs" if entity_type == "npc" else "mobs", [])
                    if not isinstance(collection, list):
                        raise ValueError("마을의 개체 목록은 배열이어야 합니다.")
                    if kind.endswith("update"):
                        entity = message.get(entity_type)
                        require_id(entity, entity_type)
                        self._upsert(collection, entity)
                        subject = f"{entity.get('name', entity['id'])} 상태 갱신"
                    else:
                        entity_id = message.get(f"{entity_type}_id")
                        if not isinstance(entity_id, str) or not entity_id:
                            raise ValueError(f"{entity_type}_id가 필요합니다.")
                        collection[:] = [item for item in collection if item.get("id") != entity_id]
                        subject = f"{entity_id} 제거"

            self.world = world
            self.updated_at = now_iso()
            if record_event:
                self.events.insert(0, {"time": self.updated_at, "type": kind, "village": village_name, "message": subject})
            del self.events[MAX_EVENTS:]
            snapshot = self._snapshot()
            for subscriber in self.subscribers:
                if subscriber.full():
                    try:
                        subscriber.get_nowait()
                    except queue.Empty:
                        pass
                subscriber.put_nowait(snapshot)
            return snapshot

    @staticmethod
    def _upsert(items: list, item: dict) -> None:
        for index, current in enumerate(items):
            if current.get("id") == item["id"]:
                items[index] = {**current, **item}
                return
        items.append(item)

    @staticmethod
    def _check_entities(village: dict) -> None:
        for key in ("npcs", "mobs"):
            if key in village:
                if not isinstance(village[key], list):
                    raise ValueError(f"village.{key}는 배열이어야 합니다.")
                for entity in village[key]:
                    require_id(entity, key[:-1])


STORE = WorldStore()


class Handler(BaseHTTPRequestHandler):
    def do_GET(self) -> None:
        path = urlsplit(self.path).path
        if path == "/api/state":
            self.send_json(200, STORE.snapshot())
        elif path == "/api/events":
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream; charset=utf-8")
            self.send_header("Cache-Control", "no-cache")
            self.send_header("Connection", "keep-alive")
            self.end_headers()
            subscriber = STORE.subscribe()
            try:
                while True:
                    try:
                        snapshot = subscriber.get(timeout=20)
                        data = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":"))
                        self.wfile.write(f"data: {data}\n\n".encode("utf-8"))
                    except queue.Empty:
                        self.wfile.write(b": heartbeat\n\n")
                    self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError, OSError):
                pass
            finally:
                STORE.unsubscribe(subscriber)
                self.close_connection = True
        else:
            filename = {"/": "index.html", "/index.html": "index.html", "/app.css": "app.css", "/app.js": "app.js", "/sample-message.json": "../sample-message.json"}.get(path)
            if filename is None:
                self.send_error(404)
                return
            file = ROOT / "sample-message.json" if path == "/sample-message.json" else DIST / filename
            content_type = {".html": "text/html", ".css": "text/css", ".js": "text/javascript", ".json": "application/json"}[file.suffix]
            body = file.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", f"{content_type}; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    def do_POST(self) -> None:
        if urlsplit(self.path).path != "/api/messages":
            self.send_error(404)
            return
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not 0 < size <= MAX_BODY:
                raise ValueError("메시지 크기는 1바이트 이상 1MB 이하여야 합니다.")
            message = json.loads(self.rfile.read(size))
            snapshot = STORE.apply(message)
            self.send_json(200, {"ok": True, "updated_at": snapshot["updated_at"]})
        except (ValueError, json.JSONDecodeError, UnicodeDecodeError) as exc:
            self.send_json(400, {"ok": False, "error": str(exc)})

    def send_json(self, status: int, value: dict) -> None:
        body = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, format: str, *args: object) -> None:
        if not self.path.startswith(("/api/events", "/api/messages")):
            super().log_message(format, *args)


def main() -> None:
    parser = argparse.ArgumentParser(description="Local world monitor")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--open", action="store_true", help="Open the dashboard in a browser")
    args = parser.parse_args()
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    server.daemon_threads = True
    print(f"월드 모니터: http://127.0.0.1:{args.port}", flush=True)
    if args.open:
        webbrowser.open(f"http://127.0.0.1:{args.port}/#overview")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
