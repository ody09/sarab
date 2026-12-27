# Sarab (سراب)

محرك خلفيات سطح مكتب فائق الخفة مكتوب بلغة **Blood** (`pre-alpha 0.0.25`) لنظام Windows 10/11، مصمم بأقل استهلاك عملي للذاكرة وبدون أي تشغيل مستمر لواجهة ثقيلة في الخلفية.

An ultra-lightweight desktop wallpaper engine for Windows 10/11 written in **Blood** (`pre-alpha 0.0.25`), built around a tiny background worker (~8–11 MB private RAM) and a separate native manager GUI.

---

## نظرة عامة / Overview

يقسم سراب العمل إلى جزئين منفصلين تماماً للحفاظ على الذاكرة أثناء تشغيل الخلفية:

1. **العامل الخلفي (`sarab.exe` — `worker/`)**: عملية خفيفة بلا نافذة (`SUBSYSTEM:WINDOWS`) تتكامل مع Windows عبر طبقة C صغيرة (`worker/platform/win32_host.c`) لتثبيت سطح الرسم خلف أيقونات سطح المكتب (`Progman` / `WorkerW`)، وإدارة أيقونة شريط المهام (System Tray)، والإيقاف التلقائي عند تشغيل تطبيق بملء الشاشة أو وضع توفير البطارية أو قفل الجلسة.
2. **مدير المكتبة والإعدادات (`sarab-manager.exe` — `manager/`)**: واجهة رسومية أصلية مبنية عبر مكتبة `pkg/ui` (D3D12 + DirectWrite) لتصفح المشاهد التوليدية والصور المحلية، معاينتها، تغيير الجودة ومعدل الإطارات، وتشغيل أو إيقاف العامل الخلفي — وعند إغلاقه لا يستهلك أي ذاكرة.
3. **النواة المشتركة (`sarab` — `core/`)**: منطق نقي قابل للاختبار للمشاهد التوليدية (`aurora`, `dunes`, `nebula`)، وفهرس المكتبة، وبروتوكول الأوامر والحالة، والإعدادات.

---

## المشاهد التوليدية والخلفيات المدعومة / Supported Wallpapers

| النوع | المعرف | الوصف |
|---|---|---|
| مشهد توليدي | `scene:aurora` (**Aurora Veil**) | أضواء شفق قطبي زمردية وبنفسجية متحركة فوق أفق قطبي |
| مشهد توليدي | `scene:dunes` (**Dune Twilight**) | شمس صحراوية منخفضة تغيب خلف كثبان متدرجة |
| مشهد توليدي | `scene:nebula` (**Nebula Drift**) | سحب سديمية بطيئة عبر فضاء عميق مرصع بالنجوم |
| صور محلية | `picture:<name>` | صور ثابتة بصيغ `PNG`, `JPEG`, `WebP`, `BMP`, `GIF` (الإطار الأول) من مجلد `%USERPROFILE%\Pictures\Sarab` |

---

## استهلاك الذاكرة والأداء المقاس / Measured Memory & CPU

القياسات التالية مأخوذة على شاشة `2560×1440` (`150%` DPI)، على Windows 11 x64 باستخدام أداة القياس الفعلية ضد `status.json`:

| الإعداد | المشهد | دقة الرسم الداخلية | FPS الفعلي | زمن الإطار | Working Set | Private Bytes |
|---|---|---|---|---|---|---|
| **Low @ 30 FPS** *(الافتراضي)* | `aurora` | `1280×720` | ~28.4 fps | 11–18 ms | ~16.4 MB | ~8.0–8.2 MB |
| **Low @ 30 FPS** *(الافتراضي)* | `dunes` | `1280×720` | ~30.0 fps | ~7 ms | ~16.4 MB | ~8.0–8.2 MB |
| **Low @ 30 FPS** *(الافتراضي)* | `nebula` | `1280×720` | ~28–32 fps | 8–19 ms | ~16.4 MB | ~8.0–8.2 MB |
| **Balanced @ 30 FPS** | `aurora` | `1708×960` | ~29 fps | 12–27 ms | ~19.2 MB | ~10.9–11.1 MB |
| **Balanced @ 30 FPS** | `nebula` | `1708×960` | ~28.6–30 fps | 14–32 ms | ~19.2 MB | ~10.9–11.1 MB |
| **High @ 30 FPS** | `nebula` | `2560×1440` | ~13.6 fps | ~72 ms | — | — |

> راجع [docs/benchmarks-and-limitations.md](docs/benchmarks-and-limitations.md) لتفاصيل المنهجية والقيود.

---

## القيود الحالية بشفافية / Honest Limitations

سراب مشروع مبني بلغة **Blood 0.0.25 (pre-alpha)** ويركز على البساطة وخفة الذاكرة؛ لذا فهو **لا يدعم حالياً**:
- تشغيل الفيديو (`MP4` / `WebM`) أو صور `GIF` المتحركة (يعرض الإطار الأول فقط).
- خلفيات الويب (`HTML/CSS/JS`) أو مشاهد `Live2D` أو حزم Steam Workshop (`.pkg`).
- **الأغلفة البديلة لسطح المهام/سطح المكتب (Custom Desktop Shells)**: إذا كنت تشغل بديل سطح مكتب يرسم نافذة معتمة فوق `Progman` (مثل نافذة GPUI الكاملة في بعض أدوات إدارة سطح المكتب)، فسيبقى سراب مثبتاً خلف `SHELLDLL_DefView` بشكل سليم لكن الغلاف المعتم سيحجب رؤيته.
- وضع الجودة `High` مع مشهد `nebula` ثقيل على المعالج (CPU software renderer)، لذا يوصى بالإبقاء على الوضع الافتراضي `Low` أو `Balanced`.

---

## البناء والتشغيل / Build, Test, and Run

### المتطلبات
- **Windows 10/11 x64**
- **Blood `0.0.25`+** في `PATH`
- **LLVM / Clang 16+** (`$env:BLOOD_CC = "...\clang.exe"`) و **Windows SDK / MSVC Build Tools**

### الأوامر

```powershell
# اختبار جميع الحزم
blood test core
blood test manager

# الفحص والتدقيق
blood check
blood lint

# بناء العامل الخلفي ومدير الواجهة
blood build worker -o dist/sarab.exe
blood build manager -o dist/sarab-manager.exe
```

### خيارات سطر الأوامر للعامل الخلفي (`sarab.exe`)

```text
sarab                                          تشغيل العامل الخلفي (نسخة واحدة فقط)
sarab --render <scene> <w> <h> <ms> <out.png>  تصيير إطار واحد إلى PNG
sarab --probe                                  فحص نوافذ سطح المكتب والشاشات
sarab --version                                عرض رقم الإصدار
sarab --help                                   عرض المساعدة
```

### ملفات البيانات والتحكم (`%LOCALAPPDATA%\Sarab`)
- `config.json`: الإعدادات (`fps`, `quality`, `pause_fullscreen`, `pause_battery`, `user_paused`)
- `selection.json`: الخلفية المختارة حالياً (`{"wallpaper": "scene:aurora"}`)
- `status.json`: نبض الحالة والأداء والذاكرة (يُحدّث كل ~0.9 ثانية)
- `control.txt`: أوامر التحكم الفورية (`set <id>`, `pause`, `resume`, `next`, `reload`, `quit`)
- مجلد الصور: `%USERPROFILE%\Pictures\Sarab`

---

## الترخيص / License

MIT — راجع [LICENSE](LICENSE).
