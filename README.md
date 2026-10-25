# Max Studio

Shaxsiy macOS DAW (JUCE 8 + Tracktion Engine), Apple Silicon uchun.

- `src/` — dastur kodi
- `tracktion_engine/` — Max Studio uchun o'zgartirilgan Tracktion Engine (JUCE ichida)
- `ara_sdk/` — Celemony ARA SDK (Melodyne va boshqa ARA plaginlar uchun)
- `WORKLOG.md` — qilingan ishlar jurnali, `TODO.md` — navbatdagi ishlar

## Mac'da yig'ish

```
bash build_mac.sh
```

Tayyor `Max Studio.app` `/Applications` ga qo'yiladi.

## GitHub'da test

Commit xabarida `[build]` bo'lsa (yoki Actions → "macOS build + self-test" → Run workflow),
GitHub Mac'da dastur yig'iladi, `selftest` rejimida ishga tushib haqiqiy amallarni tekshiradi
(master'da ko'p plugin, glue, cycle, AI, render) va tayyor ilovani `Max-Studio-app` zip qilib beradi.
