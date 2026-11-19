# Makiblur

[English](#english) · [Русский](#русский)

## English

An Adobe After Effects plug-in from the **Makimchi** set. Optical-flow motion blur: measures motion between neighboring frames and blurs along the motion vectors. Can skip duplicate frames (handy for anime) and display motion vectors.

Similar to: **ReelSmart Motion Blur (RE:Vision Effects)**.

> Written from scratch. Not affiliated with the authors of the original plug-in and contains none of their code.

### Install

1. Download `Makiblur-1.0.1-Setup.exe` from [Releases](https://github.com/Moliiknis/Makiblur/releases/latest).
2. Close After Effects and run the installer. It asks for administrator rights because the effect goes into the After Effects folder.
3. Start After Effects and open Effect > Makimchi > Makiblur.

Windows may show a SmartScreen warning because the installer is not code-signed: click "More info" → "Run anyway".

Works in After Effects 2022 and later, Windows 10/11 x64.

To uninstall: **Settings → Apps → Makiblur for After Effects**.

### Build from source

Requires Visual Studio 2022+ with "Desktop development with C++" and the [After Effects SDK](https://developer.adobe.com/after-effects/). By default the SDK is looked up in `%USERPROFILE%\Downloads\AfterEffectsSDK_27.0.0_win\AfterEffectsSDK\Examples`; set the `AESDK` environment variable to use another path.

```powershell
.\build-installer.ps1   # builds the plug-in and release\Makiblur-1.0.1-Setup.exe
```

### License

[PolyForm Noncommercial 1.0.0](LICENSE.md): free for personal and any noncommercial use, you may modify and share it. Commercial use (selling, paid client work, use in a company for profit) is not permitted by this license.

---

## Русский

Плагин для Adobe After Effects из набора **Makimchi**. Motion blur по оптическому потоку: считает движение между соседними кадрами и размывает вдоль векторов. Умеет пропускать дубли кадров (удобно для аниме) и показывать векторы движения.

Аналог: **ReelSmart Motion Blur (RE:Vision Effects)**.

> Собственная реализация с нуля. Не связан с авторами оригинального плагина и не содержит их кода.

### Установка

1. Нужно скачать `Makiblur-1.0.1-Setup.exe` со страницы [Releases](https://github.com/Moliiknis/Makiblur/releases/latest).
2. Нужно закрыть After Effects и запустить установщик. Он запросит права администратора, потому что эффект ставится в папку After Effects.
3. Нужно открыть After Effects: Эффект → Makimchi → Makiblur.

Windows может показать предупреждение SmartScreen, потому что установщик не подписан сертификатом. В этом случае нужно нажать «Подробнее» → «Выполнить в любом случае».

Работает в After Effects 2022 и новее, Windows 10/11 x64.

Для удаления нужно открыть **Параметры → Приложения → Makiblur for After Effects**.

### Сборка из исходников

Нужны Visual Studio 2022+ с «Desktop development with C++» и [After Effects SDK](https://developer.adobe.com/after-effects/). По умолчанию SDK ищется в `%USERPROFILE%\Downloads\AfterEffectsSDK_27.0.0_win\AfterEffectsSDK\Examples`, другой путь нужно задать в переменной окружения `AESDK`.

```powershell
.\build-installer.ps1   # собирает плагин и release\Makiblur-1.0.1-Setup.exe
```

### Лицензия

[PolyForm Noncommercial 1.0.0](LICENSE.md): бесплатно для личного и любого некоммерческого использования, можно изменять и делиться. Коммерческое использование (продажа, платные заказы, использование в компании ради прибыли) этой лицензией не разрешено.
