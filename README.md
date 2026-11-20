<p align="center"><img src="docs/banner.svg" width="100%" alt="Makiblur: Motion blur from the footage's own motion"></p>

<p align="center">
  <a href="https://github.com/Moliiknis/Makiblur/releases/latest"><img alt="Download" src="https://img.shields.io/github/v/release/Moliiknis/Makiblur?style=for-the-badge&label=download&color=3b82f6&labelColor=1b1b24"></a>
  <a href="https://github.com/Moliiknis/Makiblur/releases"><img alt="Downloads" src="https://img.shields.io/github/downloads/Moliiknis/Makiblur/total?style=for-the-badge&color=3b82f6&labelColor=1b1b24"></a>
  <img alt="After Effects 2022+" src="https://img.shields.io/badge/After%20Effects-2022%2B-9999ff?style=for-the-badge&labelColor=1b1b24">
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-3b82f6?style=for-the-badge&labelColor=1b1b24">
  <a href="LICENSE.md"><img alt="License: PolyForm Noncommercial" src="https://img.shields.io/badge/license-noncommercial-a1a1aa?style=for-the-badge&labelColor=1b1b24"></a>
</p>

<p align="center"><b>Motion blur from the footage's own motion</b><br><sub>Motion blur из собственного движения футажа</sub></p>

<p align="center"><b>English</b> · <a href="#русский">Русский</a></p>

<p align="center"><a href="https://github.com/Moliiknis/Makiblur/releases/latest"><b>⬇ Download Makiblur-1.1.0-Setup.exe</b></a></p>

## English

Measures how every pixel moves between frames and blurs along that motion. No keyframes, no 3D, works on any footage.

Similar to **ReelSmart Motion Blur (RE:Vision Effects)**. Written from scratch: not affiliated with its authors and contains none of their code.

<table>
<tr><td width="33%" valign="top"><b>Optical flow</b><br><sub>Dense per-pixel motion, coarse to fine.</sub></td><td width="33%" valign="top"><b>Shutter angle</b><br><sub>Up to 1440° with up to 128 samples.</sub></td><td width="33%" valign="top"><b>Quality control</b><br><sub>Fast, Normal or Best flow, smoothness, minimum motion.</sub></td></tr>
<tr><td width="33%" valign="top"><b>Anime-ready</b><br><sub>Skips duplicate frames of animation on 2s and 3s.</sub></td><td width="33%" valign="top"><b>Motion vectors</b><br><sub>Show the vectors to check what the flow sees.</sub></td><td width="33%" valign="top"><b>Two interfaces</b><br><sub>Full or Minimal in Effect Controls.</sub></td></tr>
</table>

### Two interfaces

Choose how much interface you see. Two presets come built in, **Classic** (everything in view) and **Minimal** (only the essentials), and you can build your own: which parts to show, density and accent color.

- **Effect Controls:** the first parameter, **Interface**, switches between `Full` and `Minimal`. Minimal keeps only the key controls; hidden values are kept and still work.

<p align="center"><img src="docs/controls.svg" width="760" alt="Effect Controls: Full and Minimal"></p>

### Install

1. Download **`Makiblur-1.1.0-Setup.exe`** from [Releases](https://github.com/Moliiknis/Makiblur/releases/latest).
2. Close After Effects and run the installer. It asks for administrator rights because the effect goes into the After Effects folder.
3. Start After Effects and open **Effect › Makimchi › Makiblur**.

> **SmartScreen?** The installer is not code-signed yet. Click *More info* → *Run anyway*.

<sub>After Effects 2022 or newer · Windows 10/11 x64 · Uninstall from *Settings → Apps → Makiblur for After Effects*</sub>

<details>
<summary><b>Build from source</b></summary>

Needs Visual Studio 2022+ with *Desktop development with C++* and the [After Effects SDK](https://developer.adobe.com/after-effects/). The SDK is looked up in `%USERPROFILE%\Downloads\AfterEffectsSDK_27.0.0_win\AfterEffectsSDK\Examples`; set `AESDK` to use another folder.

```powershell
.\build-installer.ps1   # builds the plug-in and release\Makiblur-1.1.0-Setup.exe
```


</details>

### The Makimchi set

| Plug-in | What it does |
|---|---|
| [Makiglow](https://github.com/Moliiknis/Makiglow) | Soft, natural glow for After Effects |
| [Makimood](https://github.com/Moliiknis/Makimood) | Cinematic color grading with a live looks window |
| **Makiblur** | Motion blur from the footage's own motion |
| [Makitor](https://github.com/Moliiknis/Makitor) | Smooth slow motion and speed ramps on the timeline |
| [Makiease](https://github.com/Moliiknis/Makiease) | Keyframe easing, one click away |
| [Makifind](https://github.com/Moliiknis/Makifind) | Find and apply any effect in two keystrokes |

### License

[PolyForm Noncommercial 1.0.0](LICENSE.md): free for personal and any noncommercial use; you may change it and share it. Commercial use (selling it, paid client work, use in a company for profit) is not allowed.

<br>

---

## Русский

Измеряет, как движется каждый пиксель между кадрами, и размывает вдоль движения. Без ключей и 3D, на любом футаже.

Аналог **ReelSmart Motion Blur (RE:Vision Effects)**. Написан с нуля: не связан с авторами оригинала и не содержит их кода.

<table>
<tr><td width="33%" valign="top"><b>Оптический поток</b><br><sub>Плотное попиксельное движение, от грубого к точному.</sub></td><td width="33%" valign="top"><b>Угол затвора</b><br><sub>До 1440° и до 128 сэмплов.</sub></td><td width="33%" valign="top"><b>Качество</b><br><sub>Поток Fast, Normal или Best, сглаживание, минимальное движение.</sub></td></tr>
<tr><td width="33%" valign="top"><b>Для аниме</b><br><sub>Пропускает дубли кадров анимации по 2 и по 3.</sub></td><td width="33%" valign="top"><b>Векторы движения</b><br><sub>Показывает векторы, чтобы проверить, что видит поток.</sub></td><td width="33%" valign="top"><b>Два интерфейса</b><br><sub>Full или Minimal в Effect Controls.</sub></td></tr>
</table>

### Два интерфейса

Можно выбрать, сколько интерфейса видно. Есть два готовых пресета: **Classic** (всё на виду) и **Minimal** (только главное). Можно и собрать свой вариант: какие части показывать, плотность и цвет акцента.

- **В Effect Controls** первый параметр **Interface**: `Full` или `Minimal`. В Minimal остаются только главные ползунки, остальные значения сохраняются и работают.

### Установка

1. Нужно скачать **`Makiblur-1.1.0-Setup.exe`** со страницы [Releases](https://github.com/Moliiknis/Makiblur/releases/latest).
2. Нужно закрыть After Effects и запустить установщик. Он запросит права администратора, потому что эффект ставится в папку After Effects.
3. Нужно открыть After Effects: **Эффект › Makimchi › Makiblur**.

> **SmartScreen?** Установщик пока не подписан сертификатом. Нужно нажать *Подробнее* → *Выполнить в любом случае*.

<sub>After Effects 2022 и новее · Windows 10/11 x64 · Удаление: *Параметры → Приложения → Makiblur for After Effects*</sub>

<details>
<summary><b>Сборка из исходников</b></summary>

Нужны Visual Studio 2022+ с *Desktop development with C++* и [After Effects SDK](https://developer.adobe.com/after-effects/). SDK ищется в `%USERPROFILE%\Downloads\AfterEffectsSDK_27.0.0_win\AfterEffectsSDK\Examples`, другую папку нужно указать в переменной `AESDK`.

```powershell
.\build-installer.ps1   # собирает плагин и release\Makiblur-1.1.0-Setup.exe
```


</details>

### Набор Makimchi

| Плагин | Что делает |
|---|---|
| [Makiglow](https://github.com/Moliiknis/Makiglow) | Мягкое естественное свечение для After Effects |
| [Makimood](https://github.com/Moliiknis/Makimood) | Кинематографичная цветокоррекция с живым окном луков |
| **Makiblur** | Motion blur из собственного движения футажа |
| [Makitor](https://github.com/Moliiknis/Makitor) | Плавный слоумо и рампы скорости прямо на таймлайне |
| [Makiease](https://github.com/Moliiknis/Makiease) | Плавность ключей в один клик |
| [Makifind](https://github.com/Moliiknis/Makifind) | Любой эффект за два нажатия |

### Лицензия

[PolyForm Noncommercial 1.0.0](LICENSE.md): бесплатно для личного и любого некоммерческого использования, можно изменять и делиться. Коммерческое использование (продажа, платные заказы, использование в компании ради прибыли) не разрешено.

<p align="center"><sub>Made with care · <b>Makimchi</b></sub></p>
