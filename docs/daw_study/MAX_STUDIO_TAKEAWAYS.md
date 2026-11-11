# Reaper + Logic -> Max Studio: bizga kerak bo'ladigan jihatlar (birlashtirilgan)

300-vazifa xulosasi (2026-11-11). Manbalar: `reaper.md`, `reaper_structure.md`, `logic.md` (o'lchov usullari o'sha
yerda). Har band: **Reaper** / **Logic** - nima qiladi (o'lchangan yoki ko'rilgan) -> **Max Studio** - nima qilamiz.
Muhimlik: **P1** - birinchi navbatda (tezlik / to'g'rilik), **P2** - keyingi, **P3** - qulaylik.
Hech narsa ulardan ko'chirilmaydi: kod yo'q, ko'rinish o'zimizniki, UI'da boshqa DAW nomlari yo'q.

---

## 1. Tezlik va yengillik (P1)

| | Reaper | Logic | Max Studio hozir | Max Studio qiladi |
|---|---|---|---|---|
| To'xtaganda hisoblash | yo'q (FX 0 %, RT 1.1 %) | yo'q (~0 %) | **bor: callback 12.7 %** | to'xtaganda jonli kirishsiz treklar hisoblanmaydi; sozlama "To'xtaganda ham FX ishlasin" + quyruq vaqti (reverb tugashi uchun) |
| O'ynaganda audio oqimi | 2.4 % | ~5 % har oqimda | 10.2 % | maqsad: shu tartib (≤ 5 %) |
| Oldindan hisoblash | treklar 200 ms oldin ishchi oqimlarda (anticipative FX) | "Playback & Live Tracks" ko'p oqimli | yo'q | jonli bo'lmagan treklarni oldindan ring-buferga hisoblash; jonli (yozilayotgan / monitor) treklar real vaqtda |
| Mute trek | umuman hisoblanmaydi | - | tekshirish kerak | mute = hisoblanmaydi (5 ms fade bilan) |
| Jim trek | kam ishlov | - | "Idle tracks sleep" bor | yoqilgan holda standart |
| Yordamchi plaginlar | - | - | 256 plagin uchun 425 ishlaydi | vol / pan / meter bitta tugunda |
| Plagin skani | o'zgarganda qayta skan, kesh | har ishga tushishda 1476 AU skan | - | fayl + sana bo'yicha kesh, faqat o'zgarganni skan |
| Disk | fayllar oqim bilan o'qiladi (11.7 MB/s 64 trekda) | - | - | shunday (RAM'ga butun fayl yuklanmaydi) |
- Tekshirish usuli: `Run audioperf test.command` (T9) - har o'zgarishdan keyin raqamlarni solishtiramiz.
- Menyu qayta qurilganda 353 ms qotish (PluginChoice kategoriyalari har safar hisoblanadi) - keshlash (P1, oson).

## 2. Ovoz dvigateli - aniqlik (P1)

- **Float mix, ichida kesish yo'q** - ikkalasida ham (Reaper 64-bit, Logic 64-bit summing; master +6 dBFS toza).
  -> bizda ham shunday bo'lishi shart; integer eksportda ogohlantirish (0 dBFS dan oshsa).
- **Fader = aniq chiziqli gain.** Reaper aniq (0.5 -> 0.250000). Logic "-6,0" -> -5.98 dB (0.02 dB xato).
  -> ko'rsatilgan dB va haqiqiy gain farqi < 0.005 dB.
- **PDC**: Reaper 4096 namuna kechikishni trek, send/bus va master'da namunagacha to'g'riladi; Logic "All" standart.
  -> barcha yo'llarda (send, bus, master, sidechain) namunagacha moslash; FX oynasida zanjir kechikishi, Performance
  oynasida har trek PDC ustuni.
- **Avtomatlashtirish har namunada** (Reaper o'lchandi; Logic "sample accurate" sozlamasi) -> ovoz / pan / send har
  namunada silliq; blok bo'yicha zinapoya yo'q.
- **Dither**: Reaper TPDF ±1 LSB, jimlikda ham ishlaydi; master / stem uchun alohida, noise shaping varianti.
  -> 16-bit eksportda TPDF standart yoqilgan, noise shaping tanlov.

## 3. Pan va pan qonuni (P1)

| | Reaper | Logic |
|---|---|---|
| Standart | 0 dB (markaz 1.0; 50 % da yaqin tomon +1.8 dB) | -3 dB Compensated (markaz 0 dB; to'liq chetda +3 dB) |
| Tanlov | 0 / -3 / -6 ... + har trek o'z qonuni | 0, -3, -3C, -4.5, -4.5C, -6, -6C |
| -3 dB egrisi | sof sinus (0.01 dB ichida) | doimiy quvvatga yaqin, sof sinus emas |
| -6 dB egrisi | aniq chiziqli | chiziqliga yaqin |
| Shkala | -100..+100 % simmetrik | -64..+63 nosimmetrik |
| Stereo trek | balance / stereo pan + width / dual pan | balancer (+ ixtiyoriy kompensatsiya) |
-> Max Studio: **standart -3 dB doimiy quvvat (sinus), markaz -3 dB** - chetga surganda sakrash yo'q; tanlov:
0 / -3 / -4.5 / -6 va "kompensatsiyalangan" (markaz 0 dB) varianti Logic'dan kelganlar uchun; **trek bo'yicha qonun**;
simmetrik shkala; stereo trek uchun balance (standart) + stereo pan (pan + width; Reaper qoidasi: qarama-qarshi kanal
|p| ga mutanosib qo'shiladi) + dual pan.

## 4. Send, bus, folder, guruh (P1-P2)

- **Send nuqtalari** (ikkalasidan): FX'dan oldin / FX'dan keyin fader'dan oldin / fader'dan keyin pan'dan oldin
  (Logic "Post Fader") / pan'dan keyin (Logic standart "Post Pan"). Reaper'da pre-fader nuqtalar pan'dan ham oldin.
  -> 4 nuqta; yangi send **0 dB** (Logic -∞ dan boshlaydi - noqulay), standart post-pan.
- **Bus avtomatik**: Logic'da bus tanlansa aux kanal o'zi yaratiladi (256 bus, qidiruv bilan). -> "yangi bus'ga send"
  bir bosishda bus trek yaratadi.
- **Folder = bus** (Reaper o'lchandi): bolalar ota trekka yig'iladi, ota to'liq trek (fader, pan, FX).
  Logic: Track Stack (folder / summing). -> folder trek = bus.
- **Guruhlar** (Reaper Track Grouping Matrix): har parametr (ovoz, pan, mute, solo, arm, faza, avtomatlashtirish
  rejimi, tahrir) bo'yicha "boshqaradi / ergashadi"; **VCA = ko'paytiruvchi** (0.5 x 0.5 = 0.25 o'lchandi,
  ergashuvchi fader joyida qoladi). Logic: Mix > Group, VCA. -> shu model.
- **Routing matritsasi** (Reaper): barcha treklar x manzillar bitta jadvalda (P2).
- **Mute / solo**: mute 5 ms fade; solo in-place (send'lar eshitiladi), alt-click = routingsiz solo; solo dim -18 dB
  (Reaper), dim -20 dB (Logic). (P2)

## 5. Meterlar va loudness (P1-P2)

| | Reaper | Logic |
|---|---|---|
| Ko'tarilish | bir zumda (15 ms ichida, 60 Hz) | - |
| Tushish | 120 dB/s (o'lchandi ~100 ±20 %) | tanlov 4 / 6.3 / 8.6 / **11.8 (IEC I, standart)** / 20 / 30 / 50 dB/s |
| Peak hold | sticky, play/seek'da tozalanadi | 800 ms |
| Turlar | peak, RMS, LUFS-M, LUFS-S, GR (x2) | peak, pre-fader metering opsiyasi |
| LUFS aniqligi | -23 LUFS signalda -23.0 (BS.1770 to'g'ri) | - |
-> Max Studio: tushish tezligi tanlovi Logic ro'yxati bilan (standart: master IEC I 11.8 dB/s, treklar tezroq);
peak hold vaqti; clip ko'rsatkichi bosilguncha qoladi; meter turi trek bo'yicha (peak / RMS / LUFS-M / LUFS-S);
pre/post-fader metering tanlovi; LUFS -23.0 sinovi testlarga.

## 6. Fader (P2)

- Reaper: 0 dB atrofida eng nozik (0 dB yonida 1 dB ≈ 12-17 px, -40 da ≈ 2 px), 0 dB da belgi; diapazon -inf..+24.
- Logic: double-click qilib qiymat yozish (fader, pan, send - hammasida).
-> bizning taper 0 dB atrofida eng nozik; double-click = qiymat yozish (fader, pan, send, plagin parametri).

## 7. Avtomatlashtirish (P2)

- Egri shakllari (Reaper o'lchandi): chiziqli (amplitudada), zinapoya, S-egri (3t²-2t³), tez boshlanish
  (1-(1-t)³), tez tugash (t³), bezier. Fader-shkalasida ovoz egrisi fader holati bo'yicha chiziqli.
- Touch qaytish: Reaper 100 ms, Logic ramp 200 ms. Yozish eshitilgan joyga (kechikish hisobga olinadi).
- Logic: write mode'dan keyin Touch'ga o'tadi; Option bilan zinapoyali qalam; region bilan birga ko'chirish "So'ra".
-> 6 shakl; touch qaytish 150 ms atrofida (sozlanadi); yozish kechikish bilan to'g'rilangan joyga.

## 8. Waveform va peak fayllar (P1-P2)

- Reaper: peak fayllar import / ochish paytida fonda, bir nechta fayl parallel, eng uzuni birinchi; alohida keshda;
  300 nuqta/s; har pikselda min/max (1 namunali impuls ham to'liq ko'rinadi); chiziqli amplituda; namuna darajasida
  nuqta + chiziq; klip gain'ini aks ettiradi.
- Rejimlar: chastota bo'yicha rang (spectral peaks), loudness bo'yicha rang (-48..0 LUFS, yashil -> qizil),
  spektrogramma.
-> ko'p darajali peak fayllar fonda (Support/Peaks, fayl xeshi bo'yicha); min/max; namuna darajasida nuqta+chiziq;
"2026" xususiyat sifatida chastota / loudness rangli rejim (P3).

## 9. Boshqaruv va sozlash - action reyestri (P2, katta)

- Reaper: hammasi raqamli action; tugmalar (KEY), makroslar (ACT), skriptlar (SCR), 22 menyu/panel, ~45 joyda
  sichqoncha modifikatorlari - hammasi matnli fayllarda.
- Logic: Key Commands, Settings > ... ; plagin oynasida "Open on insertion", oxirgi plaginlar ro'yxati.
-> **bitta ActionRegistry** (barqaror nomlar: `track.insert`, `view.mixer` ...) - menyular, tugmalar, panellar,
sichqoncha jadvali, makroslar shundan; matn (JSON) sifatida saqlanadi va import/eksport qilinadi.
**Xavfsizlik saboqi (Logic testida ko'rildi):** bitta harf tugmalari (r = yozish) kutilmaganda ishga tushadi -
bizda bitta harf tugmalari faqat fokus to'g'ri joyda bo'lganda, yozish esa tasdiq bilan / ehtiyotkor.

## 10. Loyiha fayli va sozlamalar (P2)

- Reaper: loyiha - odam o'qiy oladigan matn, yo'q kalitga standart qiymat; sozlamalar ini matn; screenset
  (10 joylashuv); skriptlar uchun kalit-qiymat ombori.
- Logic: `.logicx` paket (ichi ikkilik), "Package / Folder", audio fayllarni nusxalash tanlovi.
-> loyiha formati o'qiladigan (JSON/XML), versiya maydoni, noma'lum kalitlar saqlanib qoladi; sozlamalar bitta
"Max Studio Support" papkasida matn sifatida (boshqa Mac'ga ko'chirish oson); 5+ oyna joylashuvi (layout) saqlanadi.

## 11. Plaginlar (P2)

- Reaper: har plagin oynasida bir xil sarlavha - preset, **wet/dry**, **pin connector** (kanallarni ulash),
  parametr menyusi (trekda ko'rsatish, avtomatlashtirish, **modulyatsiya / MIDI learn**, alias), bypass;
  Container (ichma-ich zanjir); kategoriya / ishlab chiqaruvchi teglari, o'z papkalar; har plagin uchun moslik
  sozlamalari, standart preset.
- Logic: "Search and Add Plug-in" (tanlangan trekning keyingi slotiga qidirib qo'shish) - juda tez; slot menyusida
  "Recent".
-> har plagin oynasi sarlavhasi: preset, wet/dry, bypass, kanal xaritasi, parametr menyusi; "Plagin qidirib qo'shish"
buyrug'i (tugma bilan); oxirgi ishlatilganlar; kategoriya + o'z papkalar; FX zanjirida CPU % va kechikish.

## 12. Oynalar va ish oqimi (P2-P3)

- Reaper: Track Manager (barcha treklar jadvali: TCP/MCP ko'rinishi, FX, PDC, kanallar, R/M/S, lock, freeze),
  Media Explorer (BPM, tonallik, loudness, peak dB ustunlari, oldindan eshitish), Performance Meter (CPU, RT CPU,
  disk, RAM, har trek FX CPU / PDC), Big Clock, Routing Matrix.
- Logic: yangi loyiha dialogi (tempo, tonallik, o'lcham, kirish/chiqish, namuna chastotasi), yangi trek dialogi
  (turi + soni), menyu tartibi (Max Studio'da allaqachon shunday), Mixer > Options > "tanlangan kanallar uchun trek
  yaratish", Performance Meter (har oqim ustuni), buffer bo'yicha kechikish ko'rsatiladi (256 -> 12.9 ms).
-> Performance oynasi (P1 tezlik ishi uchun ham kerak), Track Manager jadvali (P2), fayl brauzerida BPM / tonallik /
loudness ustunlari (P2), buffer tanlanganda kechikish ms ko'rsatish (P3).

## 13. Eksport / render (P2)

- Reaper: master, stem, master+stem, regionlar, tanlangan itemlar; WAV 8-64 bit, dither/noise shaping alohida;
  quyruq vaqti; offline tez render.
- Logic: "barcha treklar audio fayl sifatida" (aux ham, agar trek bo'lsa), fayl nomi tokenlardan (trek nomi / raqami,
  loyiha, sana ...), "Overload Protection" normalizatsiya standart, quyruqni qo'shish.
-> stem eksport (bus/aux bilan), fayl nomi tokenlari, quyruq, dither, 0 dBFS dan oshsa ogohlantirish.

---

## Tartib (tavsiya)
1. **301**: to'xtaganda hisoblamaslik + menyu keshi (eng katta foyda, oson) -> audioperf qayta.
2. 301: yordamchi plaginlarni birlashtirish; oldindan hisoblash (render-ahead).
3. PDC barcha yo'llarda + FX/Performance oynasida kechikish ko'rsatish.
4. Pan qonuni (standart -3 dB sinus, tanlovlar, trek bo'yicha), send 4 nuqta, yangi send 0 dB.
5. Meter: tushish tezligi tanlovi (IEC I standart), peak hold, LUFS sinovi.
6. Action reyestri (katta ish, bosqichma-bosqich).
7. Qolganlari (waveform rejimlari, Track Manager, brauzer ustunlari, eksport tokenlari).
