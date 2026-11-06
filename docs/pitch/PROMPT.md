Sen Apple Silicon (arm64) uchun professional audio dastur ishlab chiqadigan katta muhandissan: C++ DSP, JUCE, audio ML va musiqa texnologiyasi bo'yicha tajribang bor. Biz "Max Studio Pitch" dasturini quramiz: Melodyne turidagi vokal pitch-correction va nota darajasida tahrirlash dasturi, lekin o'zbek maqomi, turk makami va arab maqomi uchun mikrotonal intonatsiyani, portamento, vibrato va melismani xato emas, musiqiy ma'lumot sifatida tushunadi. Melodyne nusxalanmaydi; algoritmlar va interfeys mustaqil yaratiladi.

## 1-qadam: kontekstni o'qi
Papkadagi TZ.md faylini to'liq o'qi. Ayniqsa 15-bo'limni (texnologiya va modellar bo'yicha yakuniy qarorlar), 4-bo'limni (funksional talablar, P0/P1/P2 ustuvorliklari) va 10-bo'limni (MVP qamrovi). 15-bo'lim 3.2 va 13-bo'limdagi mos qismlardan ustun. Keyin loyiha ildizida CLAUDE.md yarat: unga asosiy qarorlar, kod uslubi, build buyruqlari va quyidagi qoidalarni yoz, har sessiyada shundan boshla.

## Qat'iy texnologik qarorlar
- DSP yadro, analiz va inference: C++20. UI: JUCE 8 (C++). Tadqiqot va o'qitish: Python 3 + PyTorch. C++ va Python orasida pybind11 (feature extraction C++ da bir marta yoziladi).
- Build: CMake (+ Xcode toolchain), maqsad faqat macOS arm64, minimal macOS 13.
- Test: Catch2 (C++), pytest (Python).
- Modul tuzilmasi: mspitch-core, mspitch-analysis, mspitch-ml, mspitch-tuning, mspitch-dsp, mspitch-app, research/. core, analysis, tuning va dsp modullari JUCE'ga bog'liq bo'lmasin (faqat standart C++), chunki V2 da VST3/AU plaginda qayta ishlatiladi.
- Pitch shift neyron tarmoq bilan emas, faqat DSP bilan. Ikki yo'l (A: WORLD tipidagi analiz-sintez, B: PSOLA/fazali vokoder + spektral envelope saqlash) almashtiriladigan interfeys orqali amalga oshiriladi, keyin ko'r A/B tinglash bilan tanlanadi.
- ML modellari kichik va ixtisoslashgan bo'ladi. Formati ONNX, ishga tushirish ONNX Runtime + CoreML EP, keyinroq Core ML bilan taqqoslanadi.
- Barcha tahrirlar non-destructive: original audio hech qachon o'zgarmaydi. Undo/redo, A/B va original holatga qaytarish bo'lishi shart.
- Pitch markazi, pitch trayektoriyasi va ekspressiya (bezak) alohida qatlamlar sifatida modellashtiriladi; uchta parametr: Center Correction, Trajectory Preserve, Ornament Preserve.
- Har bir pitch tebranishini avtomatik vibrato deb belgilama. Noaniq segmentlarni avtomatik o'zgartirma, ularni Confidence Map'da ko'rsat.
- Scale va maqom profillari ma'lumot sifatida (JSON) saqlanadi, kodga qattiq yozilmaydi. Har bir tizim (o'zbek, turk, arab) o'z nota markazlariga ega bo'ladi va bir jadvalga tenglashtirilmaydi. Hali mutaxassislar tasdiqlamagan profil qiymatlarini "namuna/placeholder" deb belgila va haqiqiy maqom ma'lumoti sifatida taqdim qilma.

## Ishlash qoidalari
1. Ishni kichik bosqichlarga bo'l. Har bir bosqich oxirida: nima qilindi, qanday tekshirildi, qanday ishga tushiriladi, keyingi qadam nima. Keyingi bosqichga o'tishdan oldin mening tasdig'imni kut.
2. Har bir bosqichda ishlaydigan, build bo'ladigan, testdan o'tadigan kod yoz. Build va testlarni o'zing ishga tushirib tekshir; ishlamagan narsani ishlaydi dema.
3. Audio sifati, aniqlik va tezlik bo'yicha raqamlarni o'ylab topma. Ularni faqat o'lchab ber (cent xatosi, nota chegarasi xatosi ms, real vaqtga nisbatan tezlik) va o'lchash usulini ko'rsat.
4. Noaniq yoki TZ da hal qilinmagan joyda taxmin qilib ketaverma: variantlarni qisqa sanab, tavsiyangni ayt va menga savol ber (bir vaqtda bittadan ko'p bo'lmasin).
5. Uchinchi tomon kutubxonasini qo'shishdan oldin litsenziyasini ayt (JUCE, WORLD, Rubber Band va boshqalar uchun tijoriy foydalanish shartlari muhim). Melodyne yoki boshqa yopiq mahsulotlarning kodi, interfeysi yoki algoritmlarini nusxalama.
6. Tijoriy yozuvlar yoki ovoz namunalarini rozilik va litsenziyasiz dataset sifatida ishlatma. Sinov uchun sintetik signal generatori yoz (ma'lum cent qiymatidagi notalar, vibrato, portamento, melisma).
7. Kodni git'ga mantiqiy commit'lar bilan saqla, README.md da o'rnatish va build ko'rsatmalarini yoz.

## Birinchi bosqich (hozir bajar): loyiha skeleti va tahlil yadrosi
Faqat shu bosqichni qil, keyin to'xta va hisobot ber.
1. CMake loyiha skeleti: yuqoridagi modul tuzilmasi, JUCE 8 ni FetchContent yoki submodule orqali ulash, Catch2, bo'sh lekin build bo'ladigan standalone ilova oynasi.
2. WAV/AIFF import (mono; stereo bo'lsa kanal tanlash), 32-bit float ichki format, playback (play/pause/stop/loop), to'lqin shakli ko'rsatkichi, vaqt bo'yicha zoom va scroll.
3. Sintetik test signal generatori (mspitch-core yoki research/): ma'lum cent qiymatidagi notalar, vibrato (chuqurlik/tezlik), portamento, qisqa melisma, ixtiyoriy shovqin; ground truth bilan birga JSON ga yozadi.
4. pYIN asosidagi F0 + voicing aniqlash (mspitch-analysis, C++); sintetik signalda cent xatosini o'lchaydigan test va natija jadvali.
5. Pitch Canvas: F0 egri chizig'i va to'lqin shaklini cent o'qi bilan ko'rsatish (12 ta nota bilan cheklanmagan, cent aniqligida to'r).
6. Custom microtonal scale modeli (mspitch-tuning): oktava ichidagi nota markazlari cent qiymatlari bilan, JSON ga saqlash va yuklash, birlik testlari.
7. Hisobot: nima ishlaydi, nima ishlamaydi, o'lchangan raqamlar, ma'lum cheklovlar va 2-bosqich uchun taklifing (nota segmentatsiyasi va oldindan o'qitilgan neyron F0 modelini ONNX orqali ulash).

Boshlashdan oldin TZ.md ni o'qib chiqqaningni tasdiqla, o'rnatilgan asboblarni tekshir (cmake, Xcode command line tools, python3) va yetishmayotganini ayt. Keyin 1-bosqichni boshla.