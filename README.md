# CursorKeep

Windows program for a Cursor backup and for right-to-left Persian chat. Version 1.4.1.

Publisher: ITPersian  
Copyright (C) ITPersian 2026  
Site: https://itpersian.net/fa/

This is not part of Cursor. One window backs up chats, settings, and SSH keys, restores them, and applies a right-to-left style to the chat page.

## Download

Version 1.4.1, Windows:

https://github.com/itpersianet/CursorKeep/releases/download/v1.4.1/CursorKeep-1.4.1.exe

Run that file. It is the program.

## What it does

- Saves chats, settings, snippets, workspace storage, and SSH keys into one `.cursorkeep` file.
- Names that file with the day of the backup.
- Restores the file and links each chat to the project folder on this PC.
- Applies or removes the right-to-left chat style, and puts the style back after a Cursor update while CursorKeep is running.
- Can start with Windows and stay in the tray.

After a restore, or after the right-to-left style is written, quit Cursor completely and open it again.

## Build

From this folder, on Windows with Visual Studio 2022 Build Tools:

```
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

The program is written to `dist\CursorKeep.exe`.

---

# کیپ کرسر

برنامهٔ ویندوز برای بک‌آپ کرسر و راست‌چین کردن گفتگوی فارسی. نسخهٔ ۱.۴.۱.

ناشر: آی‌تی‌پرشین  
حق نشر ۲۰۲۶ برای آی‌تی‌پرشین  
سایت: https://itpersian.net/fa/

این برنامه بخشی از خودِ کرسر نیست. یک پنجره از گفتگوها، تنظیمات و کلیدهای SSH بک‌آپ می‌گیرد، آن را برمی‌گرداند، و سبک راست‌به‌چپ را روی صفحهٔ گفتگو می‌گذارد.

## دانلود

نسخهٔ ۱.۴.۱ برای ویندوز:

https://github.com/itpersianet/CursorKeep/releases/download/v1.4.1/CursorKeep-1.4.1.exe

همان فایل را اجرا کن. خودِ برنامه است.

## کار برنامه

- گفتگوها، تنظیمات، قطعه‌ها، فضای پروژه‌ها و کلیدهای SSH را در یک فایل `.cursorkeep` می‌ریزد.
- اسم فایل را با تاریخ همان روز می‌سازد.
- فایل را برمی‌گرداند و هر گفتگو را به پوشهٔ پروژه روی همین کامپیوتر وصل می‌کند.
- راست‌چین را می‌گذارد یا برمی‌دارد، و تا وقتی برنامه باز است، اگر آپدیت کرسر آن را پاک کند دوباره می‌نویسد.
- می‌تواند با روشن شدن ویندوز بالا بیاید و در کنار ساعت بماند.

بعد از برگرداندن بک‌آپ، یا بعد از نوشتن راست‌چین، کرسر را کامل ببند و از نو باز کن.

## ساخت

در همین پوشه، روی ویندوز با Visual Studio 2022 Build Tools:

```
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

خود برنامه در `dist\CursorKeep.exe` ساخته می‌شود.
