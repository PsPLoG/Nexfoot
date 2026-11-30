# GT-1000 USB MIDI 연결 조사 정리 (2026-11-30)

목표: Nexfoot과 BOSS GT-1000 사이에 **양방향 동기화**(GT-1000에서 바뀐 이펙트 상태를 Nexfoot이 따라가기)를 만드는 것.

## 1. 결론 요약

| 방법 | 가능 여부 | 비고 |
| --- | --- | --- |
| Nexfoot USB-A(USB1 host)에 GT-1000 직결 | **불가** | GT-1000이 Full-Speed에서 MIDI 엔드포인트를 제공하지 않음 (실측) |
| USB-C를 OTG host로 사용 | **불가** | AC632N의 USB 컨트롤러 2개 모두 Full-Speed 전용 |
| 펌웨어로 High-Speed 에뮬레이션/프록시 | **불가** | 480 Mbit/s PHY가 칩에 없음. 소프트웨어로 대체 불가 |
| EXP 잭을 MIDI IN으로 | **불가** | EXP는 보조 MCU(MS32)가 ADC로 읽음. MS32 펌웨어는 이 저장소에 없음 |
| **USB-A 핀을 UART RX(MIDI IN)로 전용** + 옵토커플러 어댑터 | **유력 (차선책)** | SDK상 USB1 D+를 UART RX로 매핑 가능. GT-1000이 DIN으로 DT1을 보내는지는 미확인 |
| Teensy 4.1 브리지 (HS host ↔ Nexfoot USB-A) | **유력 (최선책)** | USBHost_t36이 Roland 벤더 MIDI 인터페이스를 인식함 (코드 확인, 실기 미확인) |
| PC/휴대폰 브리지 + 펌웨어 수정 | 가능 | 공연 시 중계 장치 필요 |
| **BLE MIDI 어댑터(M-VAVE MIDIPORT)를 GT-1000 DIN에 연결, Nexfoot이 BLE central로 접속** | **채택 (구현됨)** | Nexfoot↔MIDIPORT 자동 연결 확인. 동기화 실기 테스트 필요 |

## 2. 실측 결과

GT-1000 `0582:0217`, bcdDevice 1.00. macOS와 Windows 11에서 같은 바이트가 측정됨
(`tools/usb_other_speed.py`, Windows는 허브 드라이버 IOCTL로 별도 드라이버 없이 읽음).

**Full-Speed (OTHER_SPEED_CONFIGURATION)**: 벤더 인터페이스 4개, 엔드포인트 0개.

```text
09 07 2d 00 04 01 00 c0 00  09 04 00 00 00 ff ff 00 00  09 04 01 00 00 ff ff 00 00
09 04 02 00 00 ff ff 00 00  09 04 03 00 00 ff ff 00 00
```

**High-Speed (CONFIGURATION, 188바이트)**:

| IF | class/sub | 내용 |
| --- | --- | --- |
| 1 alt 1 | FF/02 | 오디오 OUT `0Dh` iso, 96 kHz · 6ch · 32-bit float |
| 2 alt 1 | FF/02 | 오디오 IN `8Eh` iso, 같은 포맷 |
| 3 alt 0 | FF/03 | **MIDI** bulk OUT `03h` / IN `84h`, maxPacket **512** (HS 전용 크기), CS `06 24 F1 02 02 02` |
| 3 alt 1 | FF/03 | MIDI interrupt OUT `03h` / IN `85h` |

Nexfoot USB1 host 상태(`GET_USB_HOST_STATE`): GT-1000 연결 시 `mounted=0`, TX 대기 105 / 실제 전송 0.

## 3. 인터넷 조사

### Boss/Roland USB MIDI 일반
- Boss 기타 장비는 클래스 컴플라이언트가 아닌 **벤더 전용 USB MIDI**를 쓰고 SysEx마다 Roland 체크섬이 붙는다.
  [KatanaUSB_Midi_controller](https://github.com/SteveObert/KatanaUSB_Midi_controller/blob/master/README.md)
- 그래서 일반 USB→5핀 MIDI 호스트 어댑터는 Boss 페달과 통신하지 못한다.
  [MIDX-10 매뉴얼](https://www.scribd.com/document/531593570/MIDX10-Manual)
- Roland 매뉴얼은 USB 2.0 Hi-Speed 케이블과 포트를 요구한다.
  [JUNO-Gi 매뉴얼](https://www.manualslib.com/manual/708477/Roland-Juno-Gi.html?page=132)

### Full-Speed 호스트로 동작하는 Boss 기기 (GT-1000 아님)
- Katana, MS-3는 USB Host Shield 2.0(MAX3421E, Full-Speed 전용)으로 제어된다. 즉 이 기기들은 FS에서도 MIDI를 연다.
  [MrHaroldA/MS3](https://github.com/MrHaroldA/MS3), [snhirsch/katana-midi-bridge](https://github.com/snhirsch/katana-midi-bridge)
- GT-1000은 FS에서 MIDI를 열지 않는다 (2장 실측). 모델마다 다르다.

### GT-1000 사례
- GT-1000을 USB 호스트(MiniDexed)에 연결해 MIDI를 쓰려다 실패하고 MIDI OUT 케이블을 써야 했다는 보고.
  [MiniDexed discussion #801](https://github-users.yhajoa.workers.dev/probonopd/MiniDexed/discussions/801)
- Morningstar MC8 Pro USB Host 지원 목록에 GT-1000 없음.
  [MC8 Pro 매뉴얼](https://help.morningstar.io/en/article/mc8-pro-user-manual-1yqqr1r/)
- GT-1000CORE는 3.5 mm TRS MIDI로 제어하는 것이 일반적.
  [Morningstar 블로그](https://www.morningstar.io/post/boss-gt-1000-core-midi-control)

### Teensy 4.1 (High-Speed USB host)
- [USBHost_t36 midi.cpp](https://github.com/PaulStoffregen/USBHost_t36/blob/master/midi.cpp)의 `claim()`은
  벤더 클래스(FFh) 인터페이스라도 CS 서브타입 `F1`, `p[3]==2`("Roland vendor-specific")가 있으면 MIDI로 인정하고,
  bulk/interrupt 엔드포인트를 받는다. GT-1000 IF 3에 정확히 `06 24 F1 02 02 02`가 있다.
- 최신 Roland 기기는 `MIDIDevice_BigBuffer`를 써야 제대로 동작한다는 포럼 보고, 허브 경유 시 멈춤 보고 있음.
  [PJRC 포럼](https://forum.pjrc.com/threads/62787-MIDI-device-stops-working-when-connected-through-hub-(using-USBHost_t36-library)?p=251973)
- USBHost_t36의 SysEx는 충분히 검증되지 않았다는 언급이 있어 실기 테스트 필요.
- Linux `snd-usb-audio`에 GT-1000(`0582:0217`) 전용 quirk가 있는지는 확인하지 못함.

## 4. 차선책: USB-A 포트를 MIDI IN으로 쓰기

### 칩/SDK 확인 결과
- `IO_PORT_DP1` / `IO_PORT_DM1`은 일반 GPIO 번호로 정의됨 (`gpio.h`), 보드 코드에 `usb1_iomode(1)`이 이미 있음.
- 입력 크로스바에 `USB1DP_IN = 28`, `USB1DM_IN = 29`가 있음 (`io_imap.h`).
- `uart_dev.c`는 `rx_pin < IO_PORT_MAX`면 받아들이고 `gpio_set_fun_input_port()`로 크로스바 연결, 내부 풀업 ON.
- 현재 MIDI OUT UART(`PB0`, 31250 baud)는 TX만 사용 → 같은 UART의 RX를 `IO_PORT_DP1`에 붙이면 됨.
- **하드웨어에서는 아직 미검증.**

### 어댑터 회로 (GT-1000 MIDI OUT → Nexfoot USB-A)

```text
GT-1000 MIDI OUT (DIN)                       Nexfoot USB-A 플러그
  pin 4 ──[220Ω]──┬──► 옵토 LED 애노드
                  │
             1N4148 (역방향, LED와 병렬)
                  │
  pin 5 ──────────┴──► 옵토 LED 캐소드

  옵토 VCC ◄──────────────────────────────── pin 1 VBUS (5 V)
  옵토 GND ◄──────────────────────────────── pin 4 GND
  옵토 출력(오픈 컬렉터) ──────────────────► pin 3 D+ (USB1 DP → UART RX)
  VCC–GND 사이 0.1 µF
```

- 옵토커플러: **H11L1** (슈미트 트리거, 오픈 컬렉터, VCC 3–15 V) 또는 PC900V. 6N138도 가능하나 풀업 값에 따라 엣지가 느림.
- 출력은 오픈 컬렉터라 D+ 핀을 GND로만 당김. 풀업은 칩 내부 풀업(3.3 V)이 담당하므로 5 V가 핀에 걸리지 않음.
  엣지가 느리면 D+에 외부 풀업을 달아야 하는데, 커넥터에는 3.3 V가 없으므로 내부 풀업으로 먼저 시험.
- 확인 필요: 보드의 USB-A VBUS가 항상 켜져 있는지(호스트 전원 스위치), D+ 라인의 직렬 저항/풀다운 유무.

### 펌웨어 변경 범위
1. USB1 host MIDI 대신 "USB-A = MIDI IN" 모드: `usb1_iomode(1)`, USB1 host 비활성.
2. `md400_midi_out_uart_init()`의 `rx_pin`을 `IO_PORT_DP1`로, RX 버퍼/콜백 추가.
3. 수신 바이트를 기존 `md400_gt_rx_tap()`에 공급.
4. Identity Request, 에디터 모드 DT1, RQ1을 `md400_gt_usb1_send()` 대신 MIDI OUT으로 전송.

### 남은 위험
- GT-1000 DIN MIDI IN/OUT 양방향 동작은 사용자가 확인함 (2026-11-30).
- GT-1000 MIDI OUT이 THRU(입력 그대로 재전송) 동작이면 Nexfoot이 보낸 메시지가 되돌아오는 루프가 생기고
  GT-1000 자신의 응답이 섞이지 않을 수 있음. OUT은 GT-1000 자체 메시지를 내보내는 설정이어야 함.
