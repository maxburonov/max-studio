# Max Bridge — Intel (x86-64) plaginlar Apple Silicon'da

## Qaysi plagin bridge qilinadi
- **Faqat** natively ochilmaydiganlar: binari faqat x86_64 bo'lgan VST3 / AU / VST2 (Mach-O header'idan aniqlanadi).
- Universal (arm64+x86_64) plagin natively ochilmay qolsa, Max Studio uni `bridge-forced.txt`ga yozadi va Intel kodini
  bridge orqali ochadi (shu plagin uchun keyin ham). Ishlaydigan arm64 plaginlar hech qachon bridge'ga tushmaydi.
- DAW'da formatlar: `VST3 (Intel)`, `AU (Intel)`, `VST (Intel)`.

## Jarayon modeli
- Har bridge qilingan plagin nusxasi = bitta `Max Bridge.app` (x86_64, Rosetta, LSUIElement) jarayoni. Bitta plagin crash bo'lsa,
  faqat o'sha jarayon o'ladi: plagin bypass qilinadi (ovoz o'zgarmay o'tadi), oynada "crashed" yozuvi, `bridge.log`da CRASH.
- Watchdog jarayonni 50 ms'da tekshiradi (pipe ping time-out'ini kutmaydi).
- Skan ham alohida helper'da; crash/60 s dan uzoq osilgan plagin `bridge-blacklist.txt`ga tushadi
  (File → Plugin diagnostics → Blocked plugins'dan qaytarish mumkin).

## IPC (protokol v2, `src/bridge/BridgeProtocol.h`)
- **Control**: JUCE ChildProcess pipe, request/reply (hello, scan, load, prepare, getState, setState, show/hideEditor, setBypass, latencyChanged).
  hello'da protokol versiyasi tekshiriladi — mos kelmasa aniq xato.
- **Audio**: plagin boshiga bitta POSIX shared memory bloki (`/msb…`): audio in/out ring (16 kanal × 32768),
  MIDI in/out, parametr ring'lari (DAW audio thread → plagin, DAW UI → plagin, plagin → DAW), transport (seqlock),
  bypass/latency/statistika. Ikki nomli semafor: "work" (host→slave), "done" (slave→host).
- DAW audio thread'ida: faqat memcpy + sem_post. Alloc, lock, kutish, Obj-C yo'q.
- **Real time**: chiqish bir blok oldinga pipeline qilingan (L = maxBlock), helper kechiksa — faqat yetishmagan qism jimlik
  (dropout soni hisoblanadi), DAW hech qachon to'xtamaydi. Hisobot qilingan latency = L + plagin latency (PDC).
- **Offline render**: har blok kutiladi (aniq), latency o'sha.
- Knob DAW'da burilsa (transport to'xtagan bo'lsa ham) helper darhol qo'llaydi; getState oldidan navbatdagi o'zgarishlar ham qo'llanadi.
- Plagin oynasidagi knob → `paramsToHost` → DAW parametri (automation yozish, undo).

## Formatlar helper ichida
- VST3 va AUv2 — JUCE hosting (helper x86_64, AU shu jarayonga yuklanadi; JUCE_PLUGINHOST_AU=1, BridgeMain.cpp — Objective-C++).
- VST2 — o'z hostimiz `src/bridge/Vst2Host.h` + toza ABI tavsifi `src/bridge/Vst2Clean.h` (Steinberg SDK ishlatilmagan).
  Chunk/parametr state, MIDI in/out, TimeInfo, oyna (NSView).

## Imzolash
- `resources/MaxStudio.entitlements`, `resources/MaxBridge.entitlements`: disable-library-validation,
  allow-unsigned-executable-memory, allow-jit. `build_mac.sh` avval helper'ni, keyin app'ni imzolaydi.

## Fayllar (`~/Library/Application Support/Max Studio/`)
- `bridge.log` — skan, yuklash, crash, blacklist; `bridge-blacklist.txt`; `bridge-forced.txt`;
  `plugin-diagnostics.txt` — File → Plugin diagnostics → Write report: har plagin bundle'i: format, arxitektura, imzo,
  yo'li (native / bridge), ro'yxatdami, blacklistdami + log oxiri.

## Testlar (self-test)
- `test:gain` (helper ichidagi test plagin): aniq ovoz (0.8→0.4→0.8), parametr, state, latency 64+256, helper SIGKILL → DAW yiqilmaydi, bypass.
- `TestVst2Gain` (tests/plugins, toza header bilan yozilgan; Linux .so / Mac x86_64 .vst): skan, ovoz, latency 32+128, state, MIDI echo (+12).
- Stress: 6 nusxa, 6 jarayon, 200 blok — hammasi aniq.
- Mac'da `build_mac.sh` self-test'ni Rosetta bilan ishga tushirib `build-mac/selftest.log`ga yozadi.

## Faqat Mac'da tekshiriladiganlar
1. Rosetta ostida helper ishga tushishi va imzo (entitlements) bilan Intel plaginlarni yuklash.
2. AU (Intel) — haqiqiy plagin (masalan Audio Damage *Fusion: Field*), AU instrument.
3. Plagin oynalari helper'da (VST3/AU/VST2 NSView), DAW faol bo'lganda tepada turishi.
4. Realtime priority va Rosetta ostida dropout'lar soni (oynadagi "late blocks").
5. Native AU ro'yxatida Intel AU'ning takrorlanmasligi; AU uchun "natively ochilmadi → bridge" (AU identifikatori fayl yo'li emas — hozircha VST3/VST2 uchun avtomatik).
6. 4+ Intel plagin bir vaqtda haqiqiy loyihada.
