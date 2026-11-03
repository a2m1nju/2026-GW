# 로컬 월드 모니터

여러 바다 스테이지와 마을을 하나의 월드로 묶어 상태를 살펴보는 HTML 관제 화면입니다. 바다별 상태, 마을별 상태, NPC 상태와 체력, NPC·몬스터 수, 최근 수신 기록을 표시합니다. C++ 게임을 실행하면 현재 바다와 각 바다의 몬스터 수, 잠수정 자원 정보가 약 1초 간격으로 자동 전송됩니다. 현재 게임에는 마을과 NPC가 없어 게임 전송 상태에서는 해당 숫자가 0입니다.

## 실행

Windows에서는 저장소 루트의 `모니터링_실행.cmd`를 더블클릭하세요. 모니터 서버가 실행되고 브라우저에 관제 화면이 열립니다. 이 창을 닫으면 서버도 종료됩니다. 먼저 모니터를 켠 뒤 게임을 실행하세요. 게임 타이틀 화면부터 약 1초 간격으로 상태가 들어옵니다.

직접 실행하려면 저장소 루트에서 Python 3.10 이상으로 아래 명령을 사용합니다. 외부 패키지는 필요하지 않습니다.

```powershell
python monitor/server.py
```

브라우저에서 `http://127.0.0.1:8765/`를 엽니다. 처음에는 빈 월드가 표시됩니다. `예시 데이터 불러오기`를 누르면 세 마을의 예시 상태를 볼 수 있습니다. 다른 포트를 사용하려면 `python monitor/server.py --port 9001`로 실행합니다. 서버는 현재 PC의 `127.0.0.1`에만 바인딩됩니다.

게임의 자동 전송 주소는 `127.0.0.1:8765`로 고정되어 있습니다. 게임과 함께 사용할 때는 기본 포트로 실행하세요. 게임을 시작하면 예시 데이터 대신 실제 게임 데이터가 표시됩니다.

화면에 `서버 연결됨 · 게임 대기`가 보이면 서버는 정상이고 게임 JSON을 기다리는 상태입니다. `게임 JSON 수신 중`이면 연결된 상태입니다. 게임을 종료하거나 전송이 5초 넘게 멈추면 수신 중단으로 표시됩니다. 현재 게임에는 마을과 NPC가 없으므로 `마을 관제`의 0건은 정상입니다. 실제 데이터는 `월드 현황`의 바다별 관제와 자원 표시에서 확인하세요.

## JSON 보내기

게임 또는 별도 프로세스에서 `POST http://127.0.0.1:8765/api/messages`로 JSON 객체를 보냅니다. `Content-Type: application/json`을 사용합니다. PowerShell 예시:

```powershell
Invoke-RestMethod 'http://127.0.0.1:8765/api/messages' -Method Post -ContentType 'application/json; charset=utf-8' -Body (Get-Content -Raw -Encoding UTF8 'monitor/sample-message.json')
```

브라우저 하단의 입력창에 JSON을 붙여 넣어도 됩니다. WebSocket으로 JSON을 발행하는 다른 프로그램이 있다면 해당 `ws://` 또는 `wss://` 주소를 화면에 입력해 연결할 수 있습니다. 수신한 WebSocket 메시지는 같은 로컬 API로 전달됩니다.

메시지 형식:

| `type` | 필수 필드 | 동작 |
| --- | --- | --- |
| `world_snapshot` | `world` (`id`, `villages` 배열, 선택적 `stages` 배열) | 전체 월드 교체 |
| `stage_update` | `stage` (`id`) | 바다 스테이지 생성 또는 필드 갱신 |
| `village_update` | `village` (`id`) | 마을 생성 또는 필드 갱신 |
| `npc_update` | `village_id`, `npc` (`id`) | NPC 생성 또는 필드 갱신 |
| `mob_update` | `village_id`, `mob` (`id`) | 몬스터 생성 또는 필드 갱신 |
| `npc_remove` | `village_id`, `npc_id` | NPC 제거 |
| `mob_remove` | `village_id`, `mob_id` | 몬스터 제거 |

예시 NPC 변경 메시지:

```json
{
  "type": "npc_update",
  "village_id": "coral",
  "npc": {"id": "captain", "name": "토토 선장", "status": "warning", "hp": 52}
}
```

`world.stages`의 각 스테이지에는 `id`, `name`, `status`를 지정합니다. 현재 바다는 `world.active_stage_id`로 표시하고 마을은 `stage_id`로 바다에 연결합니다. 스테이지 자체에도 `npcs`/`mobs` 배열 또는 `npc_count`/`mob_count`를 둘 수 있습니다. 개체 변경 메시지는 `village_id` 또는 `stage_id` 중 하나를 사용합니다.

`status` 권장값은 바다·마을에 `healthy`, `warning`, `critical`; NPC에 `active`, `idle`, `warning`, `danger`, `offline`; 몬스터에 `idle`, `roaming`, `alert`입니다. 화면의 숫자는 `npcs`/`mobs` 배열 길이에서 계산합니다. 개별 목록 없이 숫자만 보낼 때는 `npc_count`와 `mob_count`를 사용할 수 있습니다. 지도 위치는 마을의 `x`, `y` 필드에 0~100 범위의 백분율로 지정합니다.

브라우저는 `/api/events`의 실시간 스트림을 구독합니다. 현재 상태는 `/api/state`에서 조회할 수 있습니다. 상태는 메모리에만 보관되므로 서버를 재시작하면 초기화됩니다. 메시지 크기 제한은 1MB입니다.
