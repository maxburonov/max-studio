# Max Studio — keyingi paketda qilinadigan ishlar (muallif aytganlari)

1. [x] F3 mixer ochilganda o'ng tomondagi master paneli qisqarib qolmasin — har doimgi (asosiy oynadagi) kattaligida tursin.
2. [x] Chap tarafdagi track paneli (asosiy oynadagi tanlangan trek kanali) F3 mixerdagi konsol uslubidagi kanal bilan bir xil bo'lsin
   (inserts, sends, I/O, auto, group, pan, I/R, S/M, shkalali fader va meter, displeylar, nom, delay comp, comments).
3. [x] Trek ikonkasi trek sarlavhasining o'rtasida (vertikal markazda), kattaroq bo'lsin; trek balandligi katta-kichik qilinsa ikonka ham shunga ergashib kattalashsin/kichiklashsin.
4. [x] Umumiy dizayn va ranglar yumshoq, ko'zga chiroyli — "2026 AI DAW" ekani bilinsin, ko'rgan odam lol qolsin
   (funksiyalar bilan ham). Namuna: design/reference-2026.png (Slimz Chain X). Namunadan olinadigan uslub:
   - fon: chuqur ko'k-qora / grafit, ozgina binafsha tus (#14151c…#1b1d27), oyna atrofida binafsha gradient;
   - kartalar: katta yumaloq burchak (10–14 px), ingichka och chegara, yumshoq soya, tanlangani och lavanda ramka bilan;
   - urg'u rangi: lavanda / indigo (#7c7cf0 atrofida), yumshoq nur (glow), dumaloq halqa ko'rsatkichlar;
   - yozuvlar: kichik, KATTA HARF, harflar orasi keng (letter-spacing), kulrang ikkinchi darajali matn;
   - zanjir: plaginlar tugunlar bilan chiziq orqali ulangan kartalar (signal oqimi ko'rinadi), har kartada nom, ishlab chiqaruvchi, power tugmasi;
   - tugmalar: tekis, yumaloq, hover'da yumshoq yorug'lik; knoblar ingichka halqa + qiymat.
   Butun dastur (yuqori panel, treklar, mixer, inspector, Quick FX, oynalar) shu uslubga keltiriladi, mavjud Studio Grey/Dark ham saqlanadi.
5. [x] Ko'zga yoqadigan animatsiyalar va "jonli" chiroqlar — ishlagan odam vizual tomondan ham maza qilsin:
   - treklarda kichik bo'lsa ham chiroqlar o'ynab tursin: trek sarlavhasida signal kelganda yumshoq porlash (rang trek rangida),
     ijro paytida aktiv kliplar ozgina yorishadi, playhead o'tgan joyda yengil iz;
   - tugmalar, panellar ochilib-yopilishi, hover — silliq (fade/slide, 120–200 ms), 60–120 Hz da;
   - metrlar, LUFS, spektr, faza — silliq harakat; record/solo/mute — yumshoq pulsatsiya;
   - Quick FX, oynalar paydo bo'lishi — yumshoq kattalashib/xira chiqib kelish; hammasi CPU'ni ko'p yemasin.
6. [x] Arrange oynasida treklar yo'q bo'sh joyga ham setka (grid) chizilsin (oxirgi trek ostida ham).
7. [x] Setka qiymatlari: 1 (takt), 1/2, 1/4, 1/8, 1/16, 1/32, 1/64, 1/128 — tanlab sozlanadi; ro'yxatda ulardan keyin 3/4, 6/8 (va triplet/nuqtali kabilar).
   Akai MPC va boshqa swing'lar shu menyuda alohida papka (submenu) ichida turadi — bosilganda ochiladi, asosiy ro'yxatni to'ldirib yubormaydi.
8. [x] Option (⌥) bosib audio/MIDI klip ustiga borilsa: kursor tagida ↔ (chap-o'ng strelka) chiqsin; ⌥ bilan sudrasa klip joyida qoladi,
   ichidagi kontent silliq suriladi (slip — avval Shift bilan deb noto'g'ri aytilgan, endi ⌥). ⌥ bilan sudramasdan bosilsa — o'sha joydan kesadi (hozirgidek).
9. [x] Fade va crossfade variantlari: klip chetidagi fade in/out ustida o'ng tugma bosilsa egri chiziq turlari chiqsin
   (linear, exponential/convex, logarithmic/concave, S-curve va h.k., uzunlik presetlari); crossfade ustida ham xuddi shunday (equal power / equal gain, egri turlari).
10. [x] Treklar balandligi ekranga sig'adigan darajagacha (maksimal — bitta trek butun arrange balandligi) kattalashtirilsin.
11. [x] Yuqoridagi Item menyusidagi barcha funksiyalar audio (va MIDI) klip ustida o'ng tugma bosilganda ham chiqsin
    (klip kontekst menyusi = Item menyusi + klipga xos bandlar), qulaylik uchun.
12. [x] Trekning bo'sh joyida ⌘ bosib turib sichqonchani sudrasa — o'sha oraliqda yangi bo'sh MIDI region (klip) chizilsin (setkaga yopishib);
    MIDI klipga ikki marta bosilsa piano roll ochilsin.
13. [x] Plugin / instrument (VST, VSTi, AU) oynasi ochilgandan keyin DAW'ning boshqa joyiga bosilsa ham yo'qolib (orqaga tushib) qolmasin —
    o'zim yopmagunimcha ekranda, asosiy oyna ustida tursin (always-on-top asosiy oynaga nisbatan, macOS'da floating panel kabi).
14. [x] Yuqori panel chapidagi ko'rinish tugmalari: "?" (Quick Help), Mixer va Piano roll / Editors (qalam) tugmalari olib tashlansin
    (ular klavishlarda va menyuda qoladi: ?, F3, F7). Qolgan tugmalar (Inspector, Toolbar) ikonkalari Logic'nikiga o'xshamasin —
    Max Studio'ning o'z uslubidagi yangi ikonkalar (yangi dizayn bilan mos).
15. [x] Glue (birlashtirish) funksiyasi: tanlangan, bir trekdagi yonma-yon kliplar bitta klipga birlashtirilsin.
    Audio uchun — bitta yangi audio faylga render qilib (bo'shliqlar jimlik bilan), MIDI uchun — notalar bitta MIDI klipga yig'iladi.
    Item menyusida, klip o'ng tugma menyusida va klavish bilan (masalan ⌘J).
