# 1.2.2 build hotfix
Replaced deprecated std::wstring_convert in transport.cpp with explicit UTF-8 encoding, including UTF-16 surrogate pairs and existing 512-byte limit. No protocol or Android changes. Strict warnings remain enabled.
Linux checks: core tests (1702684 assertions), transport crypto tests, UTF-8 encoding checks, strict transport compilation. Windows and Android full builds not run locally.
