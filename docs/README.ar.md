<div dir="rtl">

# سراب — Sarab

**محرك خلفيات سطح مكتب فائق الخفة لنظام Windows 10/11، مكتوب بلغة [Blood](https://github.com/anomalyco/blood).**

يستهلك حوالي **8.1 MB** فقط من الذاكرة الخاصة أثناء عرض الخلفيات المتحركة خلف أيقونات سطح المكتب — بدون Electron أو WebView2.

[English](../README.md) · **العربية**

---

<div align="center">
<img src="../assets/manager-preview.png" alt="واجهة سراب لإدارة الخلفيات" width="880">
</div>

---

## لماذا سراب؟

يقوم سراب بفصل **العامل الخلفي** عن **واجهة الإعدادات** للحفاظ على أقل بصمة ذاكرة ممكنة:

1. **العامل الخلفي (`sarab.exe` — `worker/`)**: عملية خفيفة بلا نافذة طرفية (`SUBSYSTEM:WINDOWS`) مع طبقة Win32 + D3D11/Media Foundation:
   - للمشاهد التوليدية والصور: يستهلك **~8.1 MB Private RAM** (`~16.4 MB` Working Set) على الوضع الافتراضي.
   - للفيديو عالي الدقة (`2K / 4K @ 60 FPS`) وروابط يوتيوب: فك تشفير عتادي على كرت الشاشة (`IMFSourceReader + IMFDXGIDeviceManager + D3D11 VideoProcessor + DirectComposition`) بزمن إطار **~1.2–2.2 ms** واستهلاك **~101 MB WS / ~120 MB Private** (أقل بنحو 3 أضعاف من مشغلات `libmpv`).
2. **مدير المكتبة والإعدادات (`sarab-manager.exe` — `manager/`)**: واجهة رسومية أصلية مبنية بمكتبة `pkg/ui` (Direct3D 12 + DirectWrite) لتصفح المشاهد والصور ومعاينتها وضبط الجودة ومعدل الإطارات، مع **لوحة إعدادات (Settings)** منزلقة تغطي الأداء والطاقة والتشغيل التلقائي والتخزين وحول البرنامج (تُفتح من زر الترس في الشريط العلوي أو *All settings* في لوحة الفحص أو عبر `sarab-manager.exe --settings`). عند إغلاق النافذة تصبح **0 MB RAM** بينما يستمر العامل في الخلفية.
3. **النواة المشتركة (`core/`)**: منطق نقي قابل للاختبار للمشاهد التوليدية، وفهرس المكتبة، والإعدادات، وبروتوكول الأوامر والحالة.

---

## المشاهد المدمجة والصور المدعومة

| Aurora Veil (`scene:aurora`) | Dune Twilight (`scene:dunes`) | Nebula Drift (`scene:nebula`) |
| :---: | :---: | :---: |
| ![Aurora Veil](../assets/promo-aurora.png) | ![Dune Twilight](../assets/promo-dunes.png) | ![Nebula Drift](../assets/promo-nebula.png) |
| شفق قطبي زمردي وبنفسجي متحرك | شمس صحراوية تغيب خلف كثبان متدرجة | سحب سديمية بطيئة عبر فضاء مرصع بالنجوم |

كما يدعم:
- الصور المحلية بصيغ `PNG`، `JPEG`، `WebP`، `BMP`، والإطار الأول من `GIF` عبر وضعها في `%USERPROFILE%\Pictures\Sarab`.
- الفيديوهات المحلية عالية الدقة وحتى 60 إطار/ثانية (`MP4`، `MKV`، `WebM`، `MOV`، `M4V`) عبر وضعها في `%USERPROFILE%\Videos\Sarab` (أو `Pictures\Sarab`).
- **روابط يوتيوب (`1080p` / `2K` / `4K` @ 60 FPS):** الصق أي رابط يوتيوب في مدير الواجهة للبث المباشر الفوري مع تخزين مؤقت تلقائي وتكرار سلس، أو حمله للعمل بدون إنترنت مع أزرار إيقاف مؤقت واستئناف وإلغاء.

---

## التحميل والتشغيل السريع

1. حمّل ملف **`Sarab-v0.4.0-win64.zip`** من صفحة [**أحدث إصدار (Latest Release)**](https://github.com/ody09/sarab/releases/latest). الحزمة محمولة (بدون مثبّت، والملفات التنفيذية غير موقّعة رقمياً — قد يظهر تحذير SmartScreen؛ اختر *More info → Run anyway*).
2. فك الضغط في أي مجلد.
3. شغّل **`sarab-manager.exe`** لاختيار الخلفية أو لصق رابط يوتيوب ثم اضغط **Start worker**.
4. لإضافة صورك أو فيديوهاتك المحلية، ضعها داخل **`%USERPROFILE%\Pictures\Sarab`** أو **`%USERPROFILE%\Videos\Sarab`** واضغط **Refresh**.
5. افتح **Settings** (زر الترس في الشريط العلوي، أو *All settings* في لوحة الفحص، أو `sarab-manager.exe --settings`) لضبط الجودة ومعدل الإطارات وجودة يوتيوب الافتراضية (`1080p` / `2K` / `4K`)، والإيقاف التلقائي، و**Start Sarab with Windows**، وتنظيف الذاكرة المؤقتة، أو **Reset defaults**. تُغلق اللوحة بزر *Esc* أو *Done* أو بالنقر خارجها.

> **تشغيل مع Windows:** خيار *Start Sarab with Windows* في الإعدادات يكتب قيمة `Sarab` في `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` بدون صلاحيات مدير، ويشير إلى `sarab.exe` المجاور لمدير الواجهة.

---

## قياسات الأداء واستهلاك الذاكرة

القياسات الفعلية على Windows 11 x64 (`2560×1440`، `150%` DPI):

| الإعداد | الخلفية | دقة الرسم الداخلية | FPS الفعلي | زمن الإطار | Working Set | Private RAM |
|---|---|---:|---:|---:|---:|---:|
| **Low @ 30 FPS** *(الافتراضي)* | `scene:aurora` | `1280×720` | ~28.4 fps | 11–18 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(الافتراضي)* | `scene:dunes` | `1280×720` | ~30.0 fps | ~7 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(الافتراضي)* | `scene:nebula` | `1280×720` | ~28–32 fps | 8–19 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(الافتراضي)* | صورة محلية | `1280×720` | ثابتة | 0 ms بالخمول | ~17.0 MB | **~8.1 MB** |
| **GPU Video (2K @ 60 FPS)** | فيديو محلي / يوتيوب | `2560×1440` | ~60 fps | **1.2–2.2 ms** | ~101.2 MB | **~120.0 MB** |
| **Balanced @ 30 FPS** | `scene:aurora` | `1708×960` | ~29 fps | 12–27 ms | ~19.2 MB | **~11.0 MB** |
| **High @ 60 FPS** | `scene:aurora` | `2560×1440` | ~16 fps | ~61 ms | ~27.4 MB | **~18.7 MB** |

راجع [benchmarks-and-limitations.md](benchmarks-and-limitations.md) للتفاصيل الكاملة.

---

## البناء من المصدر

```powershell
git clone https://github.com/ody09/sarab.git
cd sarab

blood check
blood lint
blood test core
blood test manager

blood build worker -o dist/sarab.exe
blood build manager -o dist/sarab-manager.exe
```

---

## القيود الحالية وخارطة الطريق

- لا يدعم حالياً خلفيات الويب (`HTML/JS`) أو `Live2D` أو حزم Steam Workshop (`.pkg`) أو صور `GIF` المتحركة.
- تصيير الفيديو (`MP4`/يوتيوب) يتم عتادياً عبر GPU (`D3D11 + Media Foundation`)، بينما المشاهد التوليدية تُصيّر على المعالج (يوصى بـ `Low` أو `Balanced`).
- **يوتيوب:** يحتاج أول تشغيل إلى تنزيل `yt-dlp.exe` تلقائياً داخل `%LOCALAPPDATA%\Sarab\bin` (ويُفضّل وجود `ffmpeg.exe` لإعادة التغليف السريع)؛ وعلى Windows 10 قد تحتاج امتدادات `VP9`/`AV1` المجانية من Microsoft Store لتشغيل تدفقات `2K/4K` (مدمجة افتراضياً في Windows 11).
- في حال استخدام بدائل سطح مكتب ترسم غلافاً معتماً فوق `Progman`، سيعمل سراب خلف أيقونات النظام لكن الغلاف المعتم سيحجب عرضه.
- **التغطية والاختبار والتوزيع:** القياسات والاختبارات أُجريت على Windows 11 x64 بدقة `2560×1440` و`150%`، ولم يُتحقق مباشرة من سطح مكتب Explorer القياسي أو إعداد شاشات متعددة أو Windows 10 في بيئة التطوير، ولا توجد اختبارات تحمّل طويلة المدى. التوزيع ملف `.zip` محمول فقط (بدون مثبّت أو توقيع رقمي).
- **الخطوة القادمة المقترحة:** شيدرات توليدية عتادية على كرت الشاشة (`GPU`) ومؤثرات تفاعلية مع الصوت.

---

## الترخيص

رخصة [MIT](../LICENSE).

</div>
