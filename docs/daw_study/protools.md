# Pro Tools - tahrirlash va yozish (hujjatlardan o'rganildi, 2026-11-12)

Usul: Pro Tools ishga tushirilmadi (kompyuterdagi nusxa litsenziyasiz "portable" 12.5 edi, rasmiy bepul Intro esa
saytda Cloudflare tekshiruvidan o'tmadi). Hammasi Avid'ning rasmiy qo'llanmalari va tanilgan jurnallar
(Sound On Sound, MusicTech, Production Expert) maqolalaridan olindi. **Hech narsa o'lchanmagan** - raqamlar
(masalan fade uzunligi) hujjatda qanday yozilgan bo'lsa shunday. Kod, interfeys, rasmlar ko'chirilmaydi;
Max Studio interfeysida boshqa DAW nomi yo'q.

Faqat Reaper / Logic qamramagan qism: tahrirlash va yozish.

## 1. Tahrirlash rejimlari (Edit modes)

- To'rtta rejim: Shuffle, Slip, Spot, Grid; Grid ikki xil - Absolute va Relative. F1-F4 tugmalari.
- **Slip**: erkin, hech narsaga yopishmaydi.
- **Shuffle**: klip o'chirilsa o'ngdagilar bo'sh joyni yopish uchun suriladi; klip faqat boshqa klip oldiga/ketiga
  qo'yiladi.
- **Spot**: klip aniq vaqtga raqam bilan qo'yiladi.
- **Absolute Grid**: klip boshi grid chizig'iga yopishadi. **Relative Grid**: klip grid qadami bilan suriladi, lekin
  grid'ga nisbatan o'z siljishini saqlaydi (masalan beatdan biroz oldin boshlanadigan nafas/oldingi tovush buzilmaydi).
- Grid rejimida Cmd bosib turilsa vaqtincha erkin (Slip kabi).

Max Studio: snap (grid) bor, ripple (Off / Per track / All tracks) = Shuffle'ga yaqin, Clip properties (F1) bor.
**Yo'q: Relative grid.**

## 2. Playlist va comping

- Har trekda asosiy playlist + istalgancha qo'shimcha playlist (take). Playlist View: takelar asosiy trek ostida
  qatorlarda.
- Bir qatorni solo qilib eshitish (Shift+S); tanlangan bo'lakni yuqoriga "ko'tarish" (Copy Selection to Main /
  Target Playlist, tugma yoki Option+Shift+Up).
- Takelarga 1-5 **reyting** berish va qatorlarni reyting bo'yicha filtrlash.
- Loop record har aylanishda yangi playlist yaratadi - comping uchun hammasi tayyor.
- Waveform ko'rinishida tanlov ichida takelarni aylantirib eshitish (Shift+Cmd+Up/Down).
- Guruhdagi treklarda (masalan ko'p mikrofonli baraban) comping hamma trekka birdan qo'llanadi.

Max Studio: takelar, loop record -> takelar (Shift+T), "Comp Takes" oynasi, explode takes bor.
**Yo'q: takelarga reyting va reyting bo'yicha filtr; tanlov ichida takelarni klaviatura bilan aylantirish (bor-yo'qligi
tekshiriladi).**

## 3. Fade va crossfade

- Fades dialogi: shakl (standart, S-egri, 7 ta tayyor egri), qiyalik **Equal Power / Equal Gain**:
  bir xil bo'lmagan material uchun equal power (ovoz pasaymaydi), o'zaro bog'liq (fazasi mos) material uchun equal gain.
- **Batch Fades** (Cmd+F, ko'p klip tanlab): fade-in, crossfade, fade-out uzunligi (ms) va shaklini hammasiga birdan;
  joylashuvi Pre-Splice / Centered / Post-Splice; mavjud fade'larni faqat shakli yoki faqat uzunligini o'zgartirish;
  **presetlar** (5 ta tugma, 12.3 dan).
- Yozishda punch nuqtalariga avtomatik crossfade (sozlamada uzunlik).

Max Studio: yangi kliplarga avtomatik qisqa fade, Smart Tool bilan fade/crossfade bor.
**Yo'q: ko'p klipga birdan fade (batch), equal power / equal gain tanlovi, fade presetlari, pre/centered/post joylashuv.**

## 4. Yozish

- Record rejimlari: oddiy, Loop, **QuickPunch** (ijro paytida bosib yozishga kirish/chiqish; aslida pre-roll'dan
  post-roll'gacha hammasi yozilib, keyin kerakli qism ko'rsatiladi - kech bosilsa ham boshini qaytarish mumkin).
- **Pre-roll va post-roll** (Cmd+K yoqish/o'chirish; tanlovdan oldin/keyin Option-click bilan qo'yish).
- **Record safe** va **Solo safe**: Cmd-click (Mac) / Ctrl-click (Windows).

Max Studio: punch in/out (cycle ichida), pre-roll (count-in bo'limida), solo safe (Option-click, 302) bor.
**Yo'q: post-roll; QuickPunch kabi "hammasini yozib, punch qismini ko'rsatish"; record safe.**
Eslatma: solo safe uchun Cmd-click ham qo'shilsa, Pro Tools'dan kelganlarga tanish bo'ladi.

## 5. Navigatsiya va klaviatura

- **Memory locations**: belgiga raqam bilan o'tish ("." + raqam + ".").
- **Nudge**: tanlov / klipni belgilangan qadam bilan surish (raqamli klaviaturada + / -).
- **Commands Keyboard Focus**: bitta harfli buyruqlar (a-z tugmasi bilan yoqiladi).
- Tab to transient.

Max Studio: oldingi/keyingi marker, bitta harfli buyruqlar, keyingi/oldingi transient bor.
**Yo'q: markerga raqam bilan o'tish; klipni nudge qadami bilan surish (tekshiriladi).**

## Max Studio uchun ro'yxat (taklif, muhimlik bo'yicha)

1. Batch fades: ko'p klipga birdan fade-in / crossfade / fade-out, equal power / equal gain, presetlar.
2. Take reyting (1-5) va comping oynasida reyting bo'yicha filtr.
3. Relative grid rejimi.
4. Post-roll; QuickPunch kabi "kech bosilgan punch"ni tiklash.
5. Markerga raqam bilan o'tish; nudge.
6. Record safe; solo safe uchun Cmd-click ham.

## Manbalar
- Avid, Edit modes: https://www.avid.com/pro-tools/user-guide/edit-modes
- Avid, Pro Tools First Help - Edit Modes; Absolute and Relative Grid (apps.avid.com)
- Avid, Comping with playlists: https://www.avid.com/pro-tools/user-guide/playlists
- Avid, How to fade: https://www.avid.com/pro-tools/user-guide/how-to-fade
- Avid, Pro Tools First Help - Fades dialog, Link settings, Batch fades (apps.avid.com)
- Sound On Sound: Pro Tools Fade Presets & Batch Fades; Track Comping; How to work with playlists
- MusicTech: Using Edit Modes in Pro Tools
- Pro Tools shortcut guides (Avid, record modes, pre/post-roll, solo / record safe)
