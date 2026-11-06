# Max Studio Pitch — Texnik topshiriq (TZ)

**Platforma:** macOS (Apple Silicon, arm64) **Versiya:** 1.0 (qoralama) **Hujjat maqsadi:** Oriental Pitch Engine asosidagi professional pitch-correction va vocal-editing dasturini ishlab chiqish uchun talablarni belgilash.

## 1. Umumiy ma'lumot

### 1.1. Mahsulot tavsifi

Max Studio Pitch — monofonik vokal yozuvlarini nota darajasida tahrirlash, pitch correction qilish va intonatsiyani nazorat qilish uchun desktop dastur. Asosiy farqi: dastur Sharq musiqasi (o'zbek maqomi, turk makam, arab maqom) uchun xos mikrotonal intonatsiya, glissando, portamento, vibrato va melismani xato emas, balki musiqiy ma'lumot sifatida tushunadi.

Dastur Melodyne'ning klonini yaratmaydi. Uning yopiq algoritmlari va interfeysi nusxalanmaydi; DSP arxitekturasi va intonatsiya ma'lumotlari mustaqil ishlab chiqiladi.

### 1.2. Maqsad

- Vokal notalarini 12-TET bilan cheklanmagan holda tahrirlash.
- Xonandaning tabiiy ijro xususiyatlarini (bezak, vibrato, portamento) saqlagan holda faqat pitch markazini tuzatish.
- AI yordamida nota segmentatsiyasi, bezaklarni aniqlash va tuzatish tavsiyalarini berish.
- Keyinchalik Max Studio DAW bilan integratsiya qilish.

### 1.3. Asosiy tamoyillar

1. **Oriental-first** — mikrotonal musiqa va Sharq vokal ijrosi asosiy yo'nalish.
2. **AI-assisted, not AI-controlled** — AI tavsiya beradi va tahlil qiladi; yakuniy qaror foydalanuvchida.
3. **Natural sound first** — tembr, formant, vibrato va nafas saqlanishi shart.
4. **DSP + AI gibrid arxitektura** — pitch correction to'liq neyron tarmoqqa topshirilmaydi; natija takrorlanuvchan va tahrirlanuvchan bo'lishi kerak.

### 1.4. Maqsadli foydalanuvchilar

- Musiqa prodyuserlari va ovoz muhandislari.
- Sharq musiqasi bilan ishlovchi studiyalar va aranjirovkachilar.
- Xonandalar va musiqachilar (o'z yozuvlarini tahrirlash).

## 2. Atamalar

| Atama | Ma'nosi |
| --- | --- |
| F0 | Fundamental chastota (pitch) |
| Cent | Yarim tonning yuzdan bir qismi |
| 12-TET | 12 ta teng temperatsiyali sozlanish |
| Maqom / makam / maqam | Sharq musiqasining lad-intonatsiya tizimi |
| Pitch Center | Notaning asosiy intonatsiya markazi |
| Pitch Trajectory | Nota ichidagi pitch harakati (kirish, portamento, vibrato) |
| Expression | Bezak, vibrato chuqurligi/tezligi, dinamika |
| Melisma | Bir bo'g'in ichida bir nechta nota |
| Voicing | Signalning kuylangan (davriy) qismi ekanligi |
| ARA | Audio Random Access — DAW bilan chuqur integratsiya protokoli |

## 3. Texnik talablar va texnologik stek

### 3.1. Maqsadli muhit

- Apple Silicon (M1 va undan yuqori), **native arm64** build. Rosetta ostida ishlash talab qilinmaydi.
- Minimal macOS versiyasi: dastlab macOS 13 (Ventura) tavsiya etiladi; yakuniy qaror foydalanuvchilar auditoriyasiga qarab qabul qilinadi.
- Universal binary (arm64 + x86\_64) V1 uchun majburiy emas.

### 3.2. Tavsiya etiladigan stek (yakuniy tanlov prototipdan keyin)

| Qatlam | Variant | Izoh |
| --- | --- | --- |
| Audio/DSP yadro | C++17/20 | Real-time va oflayn qayta ishlash uchun; V2'da plaginda qayta ishlatiladi |
| UI | JUCE (C++) **yoki** SwiftUI/AppKit + C++ yadro | Prototip bosqichida ikkala yondashuv solishtiriladi |
| Audio I/O | Core Audio / AVFoundation | WAV, AIFF, CAF import/eksport |
| Matematik tezlatish | Accelerate (vDSP) | FFT va vektor operatsiyalari |
| AI inference | Core ML **yoki** ONNX Runtime | Apple Neural Engine/GPU imkoniyatini baholash |
| Build | CMake + Xcode | CI uchun avtomatlashtirilgan build |
| Test | GoogleTest/Catch2 + Python (tadqiq uchun) | Algoritmlarni solishtirish uchun |

Har bir texnologiya litsenziya (ayniqsa JUCE va kutubxonalar), kechikish va unumdorlik testlaridan keyin tasdiqlanadi.

### 3.3. Arxitektura

```
Audio Input (WAV/AIFF)
  → Audio Analysis Engine (F0, voicing, harmonics, segmentation)
  → AI Interpretation Layer (ornament, scale inference, confidence, reference alignment)
  → Musical Target Engine (12-TET, maqom profili, custom tuning, reference)
  → Pitch DSP + Resynthesis (pitch shift, formant, transitions)
  → Editable Result (note editor, undo, A/B, export)
```

Talablar:

- Modullar bir-biridan ajratilgan (analysis, interpretation, target, DSP, UI) va mustaqil test qilinadi.
- DSP yadro UI'ga bog'liq emas (V2 plagin uchun qayta ishlatiladi).
- Qayta shovqin kamaytirish, vokal tiklash va pitch correction alohida modullar sifatida amalga oshiriladi.
- Barcha tahrirlar **buzilmaydigan (non-destructive)**: original audio hech qachon o'zgartirilmaydi.

## 4. Funksional talablar

Ustuvorlik: **P0** — MVP uchun majburiy, **P1** — MVP'dan keyin, **P2** — kelajak.

### 4.1. Audio import, playback va loyiha

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-1.1 | WAV va AIFF fayllarni import qilish (16/24/32-bit float, mono va stereo; stereo bo'lsa kanal tanlash) | P0 |
| FR-1.2 | Playback: play/pause/stop, loop, original/tahrirlangan versiyani tinglash | P0 |
| FR-1.3 | Zoom va scroll (vaqt va pitch o'qlari bo'yicha) | P0 |
| FR-1.4 | Loyihani saqlash va ochish (original audio havolasi, tahrirlar, sozlamalar) | P0 |
| FR-1.5 | Tahrirlangan audioni WAV/AIFF formatida eksport qilish | P0 |
| FR-1.6 | Drag & drop orqali fayl import | P1 |
| FR-1.7 | Boshqa formatlar (MP3, M4A, FLAC) import | P2 |

### 4.2. Pitch detection va nota segmentatsiyasi

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-2.1 | Monofonik vokal uchun F0 egri chizig'ini aniqlash (kamida bitta klassik algoritm: YIN/pYIN) | P0 |
| FR-2.2 | Voicing aniqlash: kuylangan tovush, undosh, nafas va sukutni ajratish | P0 |
| FR-2.3 | Notalarga avtomatik segmentatsiya (boshlanish, tugash, pitch markazi) | P0 |
| FR-2.4 | Segmentatsiyani qo'lda tuzatish: split, merge, chegarani siljitish | P0 |
| FR-2.5 | Neyron tarmoq asosidagi pitch detection (CREPE yoki o'xshash) va klassik usul bilan solishtirish | P1 |
| FR-2.6 | Detektor tanlash imkoniyati (qiyin materiallar uchun) | P1 |
| FR-2.7 | Polifonik audioni tahrirlash | Qamrovdan tashqari (MVP) |

Bir nechta algoritmlar bir xil vokal datasetida taqqoslanadi (pastki erkak registr, kuchli vibrato, yuqori registr, nafasli kuylash, uzun melismalar).

### 4.3. Mikrotonal tizim va tuning

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-3.1 | Pitch grid 12 notaga cheklanmaydi: har bir nota markazi cent aniqligida tahrirlanadi | P0 |
| FR-3.2 | Custom Microtonal scale: oktava ichidagi nota markazlarini cent qiymatlari bilan qo'lda yaratish | P0 |
| FR-3.3 | Scale'larni saqlash, import/eksport qilish (JSON); Scala (.scl) formatini qo'llab-quvvatlashni baholash | P0 / P1 |
| FR-3.4 | Tayyor profillar: 12-TET, Uzbek Maqom, Turkish Makam, Arabic Maqam (profillar bir-biriga tenglashtirilmaydi, har biri o'z markaz va qoidalariga ega) | P1 |
| FR-3.5 | Foydalanuvchi profil import qilishi va tahrirlashi | P1 |
| FR-3.6 | Scale root (tonika) va transpozitsiya | P0 |

Maqom profillarining mazmuni musiqa mutaxassislari (maqom ijrochilari, musiqashunoslar) bilan birgalikda ishlab chiqiladi va ularning tasdig'idan o'tadi.

### 4.4. Pitch correction (uch qatlamli model)

Har bir nota uch qatlamda ko'riladi:

- **Pitch Center** — asosiy intonatsiya markazi.
- **Pitch Trajectory** — kirish, ko'tarilish, pasayish, portamento, vibrato harakati.
- **Expression** — bezaklar, vibrato chuqurligi va tezligi, dinamika.

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-4.1 | **Center Correction** — nota markazini maqsadli markazga yaqinlashtirish (0–100%) | P0 |
| FR-4.2 | **Trajectory Preserve** — asl harakatning saqlanish darajasi (0–100%) | P0 |
| FR-4.3 | **Ornament Preserve** — vibrato va bezaklarni saqlash darajasi (0–100%) | P0 |
| FR-4.4 | Parametrlar global, tanlangan nota va nota guruhi darajasida qo'llanadi | P0 |
| FR-4.5 | Qo'lda pitch siljitish (cent aniqligida), pitch drag | P0 |
| FR-4.6 | Pitch Envelope Sculpting: pitch egri chizig'ini qo'lda chizish/tahrirlash | P1 |
| FR-4.7 | Timing tahrirlash: nota boshlanishi, davomiyligi, time-stretch | P0 |
| FR-4.8 | Formant nazorati (pitch'dan mustaqil siljitish) | P0 |
| FR-4.9 | Amplitude (nota balandligi/gain) tahrirlash | P1 |
| FR-4.10 | Sibilant/undosh tovushlarni himoyalash (pitch shift ta'sir qilmaydi) | P0 |

### 4.5. Oriental Pitch Engine (asosiy farqlovchi modul)

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-5.1 | **Fixed Scale** rejimi: har bir nota oldindan belgilangan intonatsiya markaziga moslanadi | P0 |
| FR-5.2 | **Contextual Intonation** rejimi: maqsad kuy yo'nalishi, qo'shni notalar va tanlangan profilga qarab o'zgarishi mumkin | P1 (prototip), P2 (to'liq) |
| FR-5.3 | **Reference Singer**: reference audio import, ikki ijroni vaqt va fraza bo'yicha moslashtirish, nota markazlarini taqqoslash | P1 (prototip) |
| FR-5.4 | Reference'dagi shubhali joylarni foydalanuvchi tasdiqlashi; reference mutlaq to'g'ri deb qabul qilinmaydi | P1 |
| FR-5.5 | Foydalanuvchi reference intonatsiyasiga yaqinlashish darajasini belgilaydi; faqat tanlangan o'zgarishlar qo'llanadi | P1 |
| FR-5.6 | **AI Scale Detection**: ehtimoliy maqom/lad, intonatsiya tizimi, nota chastotalari, noodatiy intervallar, past aniqlikdagi segmentlar | P1 |
| FR-5.7 | Scale Detection bir nechta ehtimoliy variantni ehtimollik bilan ko'rsatadi; foydalanuvchi tanlaydi. Aniq natija kafolatlanmaydi | P1 |

### 4.6. AI funksiyalar

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-6.1 | **AI Vocal Understanding**: segmentlarni sinflarga ajratish — stable note, vibrato, portamento, melisma, trill, syllable/consonant, uncertain pitch | P1 (ornament detection MVP'da prototip sifatida) |
| FR-6.2 | Har bir pitch tebranishi avtomatik vibrato deb belgilanmaydi (ataylab qilingan Sharq uslubidagi harakat vibratoga o'xshashi mumkin) | P1 |
| FR-6.3 | **Correction Confidence Map**: har bir segmentga ishonchlilik ko'rsatkichi; ishonchsiz segmentlar avtomatik o'zgartirilmaydi, alohida ko'rsatiladi | P0 (oddiy shaklda) |
| FR-6.4 | **Smart Correction**: har bir nota uchun xato ehtimoli va kontekstga qarab individual correction kuchi tavsiyasi (to'g'ri mikrotonal nota tuzatilmaydi, noaniq segment o'zgartirilmaydi) | P1 |
| FR-6.5 | **AI Ornament Editor**: vibrato depth/rate/onset, portamento duration, pitch transition curve, melisma note separation, ornament intensity | P1 |
| FR-6.6 | «Mavjud bezakni tuzatish» va «yangi bezak yaratish» — ikki alohida operatsiya | P2 |
| FR-6.7 | Multi-Take Intonation Merge, Harmony Alignment, Vocal Repair | P2 |

AI natijalari doim **tavsiya** ko'rinishida beriladi: foydalanuvchi har bir o'zgarishni ko'radi, qabul qiladi yoki bekor qiladi.

### 4.7. Tahrirlash va nazorat

| ID | Talab | Ustuvorlik |
| --- | --- | --- |
| FR-7.1 | Cheksiz (xotira ruxsat bergancha) undo/redo | P0 |
| FR-7.2 | A/B taqqoslash: original va tahrirlangan versiya | P0 |
| FR-7.3 | Tanlangan notani yoki barcha tahrirni original holatga qaytarish | P0 |
| FR-7.4 | Nota tanlash: yakka, guruh, diapazon; copy/paste | P0 |
| FR-7.5 | Tahrirlar tarixini saqlash (loyiha ichida) | P1 |

## 5. Foydalanuvchi interfeysi

Interfeys Melodyne'ning ko'rinishidan nusxa olmaydi; professional audio muharrir qulayliklarini saqlagan holda o'ziga xos dizayn qilinadi.

### 5.1. Asosiy oyna tarkibi

1. **Top Toolbar** — Select, Pitch, Timing, Split, Formant, Ornament, AI tools.
2. **Pitch Canvas** — nota segmentlari va pitch egri chiziqlari (to'lqin shakli bilan).
3. **Tuning Panel** — scale, maqom profili, reference ijro, mikrotonal markazlar.
4. **Inspector** — tanlangan notaning markazi, boshlanishi, davomiyligi, vibrato va correction parametrlari.
5. **AI Suggestions** — aniqlangan xatolar va tavsiyalar ro'yxati.
6. **Audition Controls** — original, corrected, A/B.
7. **Confidence Overlay** — AI ishonchli/ishonchsiz segmentlarni rang bilan ko'rsatadi.

### 5.2. UX talablari

- Canvas tezkor va silliq ishlashi (zoom, scroll, playback paytida ham).
- Klaviatura qisqartmalari (play, undo, split, merge va h.k.).
- macOS standartlariga mos: menyu, Dark/Light mode, trackpad jestlari, to'liq ekran.
- Foydalanuvchi AI nima qilganini doim ko'ra olishi va har bir o'zgarishni bekor qila olishi shart.
- Interfeys tili: V1'da o'zbek va ingliz tillari rejalashtiriladi (lokalizatsiya tuzilmasi boshidan qo'yiladi).

## 6. Audio sifati va DSP talablari

- Pitch o'zgartirish usullari (phase vocoder, PSOLA, WSOLA va zamonaviy time-frequency usullari) prototip bosqichida sinab ko'riladi; segment turiga qarab (barqaror qism, qisqa bezak, tranzient) turli usul ishlatilishi mumkin.
- Talab qilinadi: audio davomiyligini imkon qadar saqlash, formantlarni mustaqil nazorat qilish, tranzient va undoshlarni buzmaslik, vibrato va portamentoni saqlash, katta pitch o'zgarishlarida artefaktlarni kamaytirish.
- Ichki qayta ishlash 32-bit float (yoki yuqori) aniqlikda amalga oshiriladi; sample rate o'zgartirilmaydi (kamida 44.1–96 kHz qo'llab-quvvatlanadi).
- Eksport fayli import qilingan faylning sample rate va bit chuqurligiga mos yoki foydalanuvchi tanlovi bo'yicha bo'ladi.

## 7. Nofunksional talablar

| Yo'nalish | Talab |
| --- | --- |
| Unumdorlik | Tahlil vaqti audio davomiyligiga nisbatan o'lchanadi; aniq maqsad (masalan, real vaqtdan tezroq tahlil) M-seriyali Mac'da prototip benchmarkidan keyin belgilanadi |
| Playback | Tahrirlangan audio playback'da uzilishlarsiz (glitch-free) bo'lishi kerak; zarur bo'lsa oldindan render qilinadi |
| Xotira | 5–10 daqiqalik vokal bilan ishlashda barqaror xotira sarfi; katta fayllar uchun disk keshi |
| Barqarorlik | Buzuq yoki kutilmagan audio fayl dasturni crash qilmasligi kerak; avtomatik saqlash va tiklash |
| Takrorlanuvchanlik | Bir xil kirish va sozlamalar — bir xil natija (deterministik DSP) |
| Xavfsizlik va maxfiylik | Foydalanuvchi audiosi lokal qayta ishlanadi; internetga yuborish faqat aniq rozilik bilan |
| Tarqatish | Kod imzolash (code signing) va notarizatsiya; .dmg yoki .pkg o'rnatuvchi |
| Kengaytiruvchanlik | DSP yadro V2'da VST3/AU plagin sifatida qayta ishlatilishi mumkin bo'lishi kerak |

## 8. Ma'lumotlar va AI modellarini o'qitish

### 8.1. Dataset

Kerakli materiallar:

- Quruq (effektsiz) vokal yozuvlari.
- O'zbek milliy va maqom ijrolari; turk makam va arab maqom vokallari.
- Vibrato, trill, melisma va portamento namunalari.
- To'g'ri va noto'g'ri kuylangan notalar juftliklari.
- Professional ijrochilarning tasdiqlangan intonatsiya namunalari.

Har bir audio uchun belgilanadi: pitch egri chizig'i, nota chegaralari, bezak turi, ehtimoliy tuning tizimi, ishonchlilik belgilari.

### 8.2. Annotatsiya va sifat nazorati

- Annotatsiya yo'riqnomasi tuziladi; belgilashni mutaxassislar (musiqachi/vokalist) bajaradi yoki tekshiradi.
- Bir qismi bir nechta annotator tomonidan belgilanib, kelishuv darajasi tekshiriladi.
- Dataset train/validation/test qismlarga ajratiladi; test qismi o'qitishda ishlatilmaydi.

### 8.3. Huquqiy masalalar

- Tijoriy yozuvlar va ovoz namunalaridan foydalanishdan oldin mualliflik huquqi va ijrochilarning yozma roziligi hal qilinadi.
- Shartnomalar (rozilik shakllari) dataset yig'ishdan oldin tayyorlanadi.
- Ishlatiladigan barcha uchinchi tomon kutubxonalari va model og'irliklarining litsenziyasi tijoriy foydalanishga mosligi tekshiriladi.

## 9. Rivojlantirish bosqichlari

### 9.1. Mahsulot versiyalari

| Versiya | Mazmun |
| --- | --- |
| **V1** | Standalone macOS dastur: WAV/AIFF import, nota tahrirlash, pitch correction, mikrotonal scale, undo/redo, eksport. Oriental Context prototipi va AI ornament detection (boshlang'ich) |
| **V2** | DAW plagin: VST3 va AU (kerak bo'lsa AAX), Max Studio ichida ishlash; ARA integratsiyasi alohida bosqichda |
| **V3** | Professional AI ekotizimi: Reference Singer (to'liq), multi-take alignment, AI Ornament Editor, dublalarni solishtirish, rivojlangan tuning kutubxonasi |

### 9.2. Taxminiy reja

Quyidagi muddatlar kafolat emas; jamoa tajribasi, mavjud kod, DSP sifati va datasetga bog'liq.

| Bosqich | Muddat | Natija |
| --- | --- | --- |
| 1. Texnik prototip | 1–4 hafta | Pitch detection taqqoslash, playback, pitch grafigi, custom tuning modeli |
| 2. Birinchi DSP editor | 5–12 hafta | Nota segmentatsiyasi, pitch correction, formant va timing, eksport |
| 3. Oriental Engine va AI | 3–6 oy | Annotatsiyalangan dataset, maqom profillari, ornament detection, reference intonation |
| 4. Professional beta | 6–12+ oy | Qo'shimcha testlar, optimizatsiya, plagin integratsiyasi, loyihalarni saqlash, barqarorlik |

## 10. MVP (V1) qamrovi

### 10.1. MVP'ga kiradi

1. Audio import va playback (WAV/AIFF, loop, zoom).
2. Pitch detection va nota segmentatsiyasi (qo'lda tuzatish bilan).
3. Custom microtonal tuning (cent qiymatlari, interval xaritasi, scale saqlash).
4. Natural pitch-shift engine (pitch correction, formant nazorati).
5. Note editor, undo/redo, A/B, eksport.
6. AI ornament detection (vibrato, portamento, noaniq segmentlarni belgilash) — prototip darajasida.
7. Oriental Context prototipi (reference ijro va maqom intonatsiya profillari) — prototip darajasida.

### 10.2. MVP'ga kirmaydi

- Polifonik audioni nota darajasida tahrirlash.
- DAW plagin va ARA integratsiyasi.
- Multi-Take Merge, Harmony Alignment, to'liq Vocal Repair.
- Real-time (jonli) pitch correction.
- Bulutli xizmatlar va akkaunt tizimi.

## 11. Test va qabul mezonlari

Sifat subyektiv «yaxshi eshitiladi» bilan cheklanmaydi; o'lchanadigan test protokoli qo'llanadi.

### 11.1. Test metrikalari

| Test | O'lchanadigan natija |
| --- | --- |
| Pitch aniqligi | Ground truth bilan F0 farqi (cent hisobida) |
| Note segmentation | Nota boshlanishi va tugashi xatoligi (ms) |
| Microtonal aniqlik | Maxsus intonatsiya markazlariga nisbatan xatolik (cent) |
| Ornament preservation | Original vibrato va pitch harakatining saqlanishi |
| Audio quality | Artefaktlar, fazaviy buzilish, tembr o'zgarishi; ko'r tinglash (blind listening) testi |
| Processing speed | Hisoblash vaqti / audio davomiyligi |
| Reliability | Noto'g'ri aniqlangan segmentlarni xavfsiz boshqarish |

Sonli maqsad qiymatlari prototip benchmarkidan keyin shu hujjatga qo'shiladi (aniqlikni oshirish vibratoni yo'qotishi mumkin, shuning uchun metrikalar birgalikda optimallashtiriladi).

### 11.2. Test materiallari

- Oddiy pop vokal.
- Kuchli melismali va vibratoli Sharq vokali.
- Maxsus mikrotonal notalardan tashkil topgan nazorat yozuvi (sintetik va jonli).

Har bir test uchun original, tahrirlangan va reference versiyalar tinglanib, natijalar o'lchanadi.

### 11.3. MVP qabul mezonlari

1. P0 talablarning barchasi bajarilgan va tekshirilgan.
2. Dastur M-seriyali Mac'da native arm64 ishlaydi va 10 daqiqalik vokal fayli bilan crash qilmaydi.
3. Custom microtonal scale yaratilib, notalar cent aniqligida shu markazlarga moslashtiriladi (nazorat yozuvida o'lchanadi).
4. Center/Trajectory/Ornament parametrlari ishlaydi va vibrato saqlanishi ko'r tinglash testida tasdiqlangan.
5. Undo/redo, A/B va original holatga qaytarish xatosiz ishlaydi.
6. Eksport qilingan fayl sifati belgilangan audio quality testidan o'tgan.

## 12. Xavflar va ularni kamaytirish

| Xavf | Chora |
| --- | --- |
| DSP sifati (artefaktlar, tembr buzilishi) | Dastlabki bosqichda bir nechta algoritm solishtiriladi; segment turiga qarab usul tanlanadi |
| Maqom intonatsiyasi bo'yicha ma'lumot yetishmasligi | Mutaxassislar bilan hamkorlik; profillar foydalanuvchi tomonidan tahrirlanadigan qilinadi |
| Dataset yig'ish va annotatsiya murakkabligi | Kichik, sifatli datasetdan boshlash; bosqichma-bosqich kengaytirish |
| AI noto'g'ri tasniflashi (vibrato/bezak) | Confidence Map, tavsiya rejimi, qo'lda nazorat |
| Mualliflik huquqi | Rozilik va litsenziyalar; o'z yozuvlarini yig'ish |
| Loyiha hajmi katta (kichik jamoa) | MVP qamrovini qat'iy cheklash; monofonik vokalga e'tibor |
| Melodyne bilan o'xshashlik | Yopiq algoritm va interfeysni nusxalamaslik; mustaqil arxitektura |

## 13. Ochiq savollar (qaror kutilmoqda)

1. UI texnologiyasi: JUCE yoki SwiftUI/AppKit + C++ yadro?
2. Minimal macOS versiyasi qaysi bo'lsin?
3. AI inference uchun Core ML yoki ONNX Runtime?
4. Birinchi navbatda qaysi maqom profili ishlab chiqiladi (o'zbek maqomi, turk makam yoki arab maqom)?
5. Reference intonatsiya va dataset uchun mutaxassis-xonandalar bilan hamkorlik kim orqali tashkil etiladi?
6. Jamoa tarkibi (DSP dasturchi, ML muhandis, UI dasturchi, musiqa mutaxassisi) va byudjet.
7. Max Studio DAW bilan integratsiya uchun mavjud audio engine arxitekturasi (qaysi til va protokol)?
8. Litsenziya/savdo modeli (bir martalik, obuna, bepul demo)?

## 14. Tavsiya etiladigan birinchi qadam

Birinchi bosqichda **Oriental Pitch Engine** yadrosini quramiz: F0 aniqlash va nota segmentatsiyasi, custom microtonal pitch-grid, hamda oddiy, lekin sifatli pitch-shift. Shundan keyin AI ornament detection va Reference Singer modullari qo'shiladi.

## 15. Texnologiya va modellar bo'yicha yakuniy qarorlar (optimallashtirilgan)

**Muhim:** bu bo'lim 3.2-bo'limdagi «tavsiya etiladigan stek» jadvalini va 13-bo'limdagi 1–3-savollarni almashtiradi. Ziddiyat bo'lsa, shu bo'lim ustun.

### 15.1. Asosiy qaror: kichik, ixtisoslashgan modellar + klassik DSP

Katta universal neyron tarmoq o'rniga, har bir vazifa uchun alohida kichik model yoki klassik algoritm ishlatiladi. Sabablari: (1) oflayn tahrirda natija takrorlanuvchan va tushuntiriladigan bo'lishi kerak; (2) annotatsiyalangan Sharq vokal ma'lumoti kam, katta modelni o'qitish uchun yetmaydi; (3) kichik modellar Apple Silicon'da tez ishlaydi; (4) har bir modulni alohida baholash va almashtirish mumkin. **Audio resintez (pitch shift) neyron tarmoq bilan qilinmaydi** — faqat DSP.

### 15.2. Dasturlash tillari

| Qatlam | Til / texnologiya | Sabab |
| --- | --- | --- |
| DSP yadro, analiz, ML inference | **C++20** | Past kechikish, deterministik, V2'da VST3/AU plaginda qayta ishlatiladi; ARA SDK ham C++ |
| UI va dastur qobig'i | **JUCE 8 (C++)** | Bitta kod bazasi: standalone (V1) → VST3/AU plagin (V2); maxsus pitch canvas'ni o'zimiz chizamiz |
| macOS'ga xos qismlar (fayl dialoglari, litsenziya, imzolash) | Objective-C++ / oz miqdorda Swift | Faqat JUCE yetmagan joylarda |
| Tadqiqot, model o'qitish, dataset asboblari | **Python 3 + PyTorch** | Eng tez eksperiment sikli; ML ekotizimi |
| Python ↔ C++ ko'prigi | **pybind11** | Feature extraction C++ da bir marta yoziladi, Python'dan chaqiriladi — o'qitish va ishlatish orasidagi nomuvofiqlik (train/serve skew) yo'qoladi |
| Build / CI | CMake + Xcode, GitHub Actions (macOS arm64 runner) | Avtomatik build va regressiya testlari |
| Test | Catch2 (C++), pytest (Python) |  |

**Nima uchun SwiftUI emas:** UI Swift'da yozilsa, V2'da plagin uchun UI qayta yoziladi va DSP bilan C++ ko'prik kerak bo'ladi. JUCE bilan bitta kod bazasi saqlanadi. **Nima uchun Rust emas:** audio plagin va ARA ekotizimi C++ ga asoslangan; Rust qo'shimcha integratsiya xarajati beradi.

**Litsenziya ogohlantirishi:** JUCE yopiq (closed-source) tijorat mahsulot uchun tijorat litsenziyasini talab qiladi; V1 oldidan shartlar tekshiriladi. Barcha tashqi kutubxonalar (WORLD, Rubber Band va boshqalar) uchun ham tijoriy foydalanish shartlari yozma tekshiriladi.

### 15.3. Modellar: nima asosida qurish

| # | Vazifa | Yondashuv | Dastlabki asos | O'qitish |
| --- | --- | --- | --- | --- |
| 1 | **F0 (pitch) aniqlash** | Baza: pYIN (klassik). Asosiy: oldindan o'qitilgan vokal-pitch neyron model (CREPE yoki RMVPE turidagi), keyin bizning ma'lumotda fine-tune | Ochiq modellar | Fine-tune (kam ma'lumot yetarli). Past erkak registr va kuchli vibratoda alohida tekshiriladi |
| 2 | **Voicing / undosh ajratish** | F0 modelining ishonchlilik chiqishi + klassik belgilar (harmoniklik, energiya, spektral tekislik) → kichik klassifikator | Klassik DSP + yengil model | Kichik ma'lumotda o'qitiladi |
| 3 | **Nota segmentatsiyasi va bezak klassifikatsiyasi** (stable, vibrato, portamento, melisma, trill, undosh, noaniq) | Kirish: xom audio emas, **F0 egri chizig'i + voicing + energiya + harmonik belgilar** (10 ms qadam). Model: 1D-CNN + BiGRU yoki kichik TCN; ko'p vazifali chiqishlar (nota chegarasi, sinf, ishonchlilik) | Vokal transkripsiya ishlari (masalan, Basic Pitch g'oyalari) | Xom audioga qaraganda ancha kam ma'lumot talab qiladi; interpretatsiya qilish oson |
| 4 | **Maqom / lad aniqlash** | Avval **statistik**: cent aniqligidagi pitch-class gistogrammasi (5–10 cent bin), tonika aniqlash, profil shablonlari bilan taqqoslash (Turk makamida pitch-taqsimot asosidagi usullar adabiyotda mavjud). Keyin ixtiyoriy yengil klassifikator | Musiqashunoslik adabiyoti | Neyron tarmoqsiz ham ishlaydi; natija top-k ehtimolliklar bilan |
| 5 | **Reference ijroni moslashtirish** | **DTW** (dynamic time warping) F0/cent belgilari bo'yicha, so'ng nota darajasida moslash | Klassik algoritm | O'qitish talab qilinmaydi |
| 6 | **Contextual Intonation** | V1: profil ichida har bir daraja uchun kontekstga bog'liq (yuqoriga/pastga harakat) cent-siljish jadvali (qoidaga asoslangan). Keyin: kichik model (MLP/gradient boosting) qo'shni notalar va yo'nalishdan maqsad siljishini taxmin qiladi | Mutaxassis ma'lumoti + reference ijrolar | Mutaxassislar tasdiqlagan ma'lumotda |
| 7 | **Confidence (ishonchlilik)** | Model chiqishlari kalibrovka qilinadi (temperature scaling); zarur bo'lsa ansambl | Standart usul | Validatsiya to'plamida kalibrovka |
| 8 | **Smart Correction tavsiyasi** | Alohida model emas: nota markazi xatosi + ishonchlilik + bezak sinfi + profilga masofa asosidagi qoida/yengil regressor | Qoidalar | Foydalanuvchi qabul/rad etgan tavsiyalardan keyinchalik o'rganish mumkin |

### 15.4. Pitch shift va resintez (DSP)

Neyron resintez V1'da ishlatilmaydi. Prototip bosqichida ikkita yo'l yonma-yon qurilib, **ko'r tinglash (blind A/B) testi** bilan tanlanadi:

- **A yo'li:** WORLD tipidagi analiz-sintez (F0, spektral envelope, aperiodiklik): formantni pitch'dan mustaqil boshqarish oson. Xavfi: ba'zi signallarda sintetik tovush.
- **B yo'li:** o'zimizning PSOLA/fazali vokoder asosidagi siljitish + spektral envelope saqlash (cepstral/true-envelope) + fazani qulflash. Xavfi: ko'proq ishlab chiqish talab qiladi.

Segment turiga qarab (barqaror qism, tranzient, undosh) usul almashtirilishi mumkin. Undosh va sibilantlar pitch siljitishdan chetlab o'tiladi. Time-stretch uchun mavjud ochiq kutubxonalar (litsenziyasi mos bo'lsa) taqqoslanadi. Neyron vokoder — faqat P2 darajadagi tadqiqot, V1 va V2'ga kirmaydi.

### 15.5. Inference (ishlatish) qarori

- Model formati: **ONNX** (yagona manba format). Ishga tushirish: **ONNX Runtime + CoreML execution provider** (Neural Engine/GPU dan foydalanish uchun).
- 1–4-hafta ichida bir xil modelni to'g'ridan-to'g'ri **Core ML** (coremltools) bilan ham o'lchab ko'riladi. Agar Core ML sezilarli tez yoki aniqroq bo'lsa, macOS uchun Core ML tanlanadi; ONNX zaxira sifatida qoladi (kelajakda Windows uchun ham foydali).
- Modellar fp16 ga kvantlanadi; sifat tushishi validatsiya to'plamida o'lchanadi.
- Analiz oflayn bajariladi (fayl import qilinganda, fon oqimida); UI bloklanmaydi.

### 15.6. O'qitish strategiyasi (ma'lumot kam bo'lgani uchun)

1. **Sintetik ma'lumot:** ma'lum mikrotonal notalar, vibrato, portamento va melismali sun'iy vokal egri chiziqlari va sintez qilingan audio generatsiya qilinadi — ground truth bepul. Haqiqiy yozuvlar ma'lum cent miqdoriga siljitilib, augmentatsiya qilinadi.
2. **Oldindan o'qitilgan modellar** (F0) ustiga fine-tune; noldan o'qitishdan qochish.
3. **Faol o'rganish (active learning):** model avval yozuvni oldindan belgilaydi, mutaxassis faqat tuzatadi — annotatsiya tezlashadi. Annotatsiya asbobi sifatida dasturning o'z muharriridan foydalanish mumkin.
4. **Bo'lish qoidasi:** train/validation/test xonanda bo'yicha ajratiladi (bir xonanda ikki to'plamda bo'lmaydi), shuningdek maqom bo'yicha muvozanat saqlanadi.
5. **Pilot hajm:** dastlab kichik, yuqori sifatli belgilangan to'plam (soatlar darajasida, aniq miqdor pilotdan keyin belgilanadi) — so'ng kengaytiriladi.
6. **Baholash:** F0 uchun raw pitch/chroma accuracy (50 cent va qat'iyroq 10 cent chegara), nota chegarasi uchun onset F1 (mir\_eval turidagi metrikalar), bezak sinflari uchun F1, ishonchlilik uchun kalibrovka xatosi, shuningdek 11-bo'limdagi audio sifat testlari.

### 15.7. Ma'lumot manbalari va huquqiy ehtiyot

Ochiq musiqa-tadqiqot korporalari (masalan, turk makami bo'yicha) ko'pincha **nokommersiya** litsenziyasi bilan tarqatiladi: ular tadqiqot va baholash uchun foydali, lekin tijoriy mahsulot modelini shu ma'lumotda o'qitish uchun litsenziyani alohida tekshirish kerak. Tijoriy modellar uchun asosiy manba — o'zimiz yozgan va ijrochilar yozma rozilik bergan quruq vokal yozuvlari bo'lishi kerak.

### 15.8. Kod bazasi tuzilmasi

| Modul | Mazmun |
| --- | --- |
| `mspitch-core` | Audio buferlar, vaqt/cent birliklari, loyiha modeli, undo/redo (UI'siz) |
| `mspitch-analysis` | F0, voicing, feature extraction, segmentatsiya (pybind11 orqali Python'ga ochiladi) |
| `mspitch-ml` | Model yuklash, inference, kalibrovka |
| `mspitch-tuning` | Scale/maqom profillari, cent xaritalari, Contextual Intonation qoidalari |
| `mspitch-dsp` | Pitch shift, formant, time-stretch, undosh himoyasi |
| `mspitch-app` | JUCE UI (standalone); V2'da `mspitch-plugin` |
| `research/` (Python) | O'qitish, dataset asboblari, baholash skriptlari |

Qoida: `core`, `analysis`, `tuning`, `dsp` modullari JUCE'ga bog'liq bo'lmaydi — faqat standart C++ — shunda ular alohida test qilinadi va plaginda qayta ishlatiladi.

### 15.9. 13-bo'limdagi ochiq savollarga javoblar

| Savol | Qaror |
| --- | --- |
| 1. UI texnologiyasi | JUCE 8 (C++), bitta kod bazasi |
| 2. Minimal macOS | macOS 13+ (Ventura); yakuniy qiymat foydalanuvchi auditoriyasini ko'rib tasdiqlanadi |
| 3. Inference | ONNX Runtime + CoreML EP; Core ML bilan 1–4-hafta ichida taqqoslanadi |
| 4. Birinchi maqom profili | **Taklif:** o'zbek maqomi (asosiy maqsad) bilan birga, ochiq adabiyoti ko'p bo'lgan turk makami — metodologiyani tekshirish uchun. O'zbek profil mutaxassislar bilan ishlab chiqiladi |

### 15.10. Qaror nuqtalari (prototipdan keyin tasdiqlanadi)

| Hafta | Savol | Mezon |
| --- | --- | --- |
| 2 | Qaysi F0 usuli asosiy bo'ladi? | Test to'plamida cent xatosi, past registr va vibratoda barqarorlik, tezlik |
| 3 | WORLD (A) yoki PSOLA/fazali vokoder (B)? | Ko'r tinglash testi: tabiiylik, artefaktlar, formant nazorati |
| 4 | ONNX Runtime yoki to'g'ridan-to'g'ri Core ML? | Tezlik, aniqlik, operatsiyalarni qo'llab-quvvatlash |
| 4 | JUCE litsenziya modeli | Yuridik tekshiruv va biznes model |
| 12 | Segmentatsiya modeli kerakmi yoki qoidalar yetadimi? | Qoidaga asoslangan baza bilan taqqoslash (onset F1) |

### 15.11. Birinchi 4 haftalik amaliy reja

1. CMake + JUCE loyiha skeleti, WAV/AIFF import, playback, pitch canvas (cent o'qi bilan).
2. Python tadqiqot muhiti, 20–30 ta xilma-xil vokal fayldan iborat kichik test to'plami (pop, Sharq, nazorat yozuvi) va ground truth.
3. pYIN va oldindan o'qitilgan neyron F0 modelini ONNX orqali C++ ga ulash, ikkalasini test to'plamida solishtirish.
4. Custom microtonal scale modeli (JSON), nota markazi va cent siljitish.
5. Pitch shift A va B yo'llarining birinchi versiyalari, ko'r tinglash testi.
