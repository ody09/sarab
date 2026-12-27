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

1. **العامل الخلفي (`sarab.exe` — `worker/`)**: عملية خفيفة بلا نافذة طرفية (`SUBSYSTEM:WINDOWS`) تتكامل مع Windows عبر طبقة C صغيرة (`worker/platform/win32_host.c`) لتثبيت الخلفية خلف أيقونات سطح المكتب (`Progman` / `WorkerW`)، وإدارة أيقونة شريط المهام، والإيقاف التلقائي — باستهلاك **~8.1 MB Private RAM** (`~16.4 MB` Working Set) على الوضع الافتراضي.
2. **مدير المكتبة والإعدادات (`sarab-manager.exe` — `manager/`)**: واجهة رسومية أصلية مبنية بمكتبة `pkg/ui` (Direct3D 12 + DirectWrite) لتصفح المشاهد والصور ومعاينتها وضبط الجودة ومعدل الإطارات، وعند إغلاقها تصبح **0 MB RAM** بينما يستمر العامل في الخلفية.
3. **النواة المشتركة (`core/`)**: منطق نقي قابل للاختبار للمشاهد التوليدية، وفهرس المكتبة، والإعدادات، وبروتوكول الأوامر والحالة.

---

## المشاهد المدمجة والصور المدعومة

| Aurora Veil (`scene:aurora`) | Dune Twilight (`scene:dunes`) | Nebula Drift (`scene:nebula`) |
| :---: | :---: | :---: |
| ![Aurora Veil](../assets/promo-aurora.png) | ![Dune Twilight](../assets/promo-dunes.png) | ![Nebula Drift](../assets/promo-nebula.png) |
| شفق قطبي زمردي وبنفسجي متحرك | شمس صحراوية تغيب خلف كثبان متدرجة | سحب سديمية بطيئة عبر فضاء مرصع بالنجوم |

كما يدعم الصور المحلية بصيغ `PNG`، `JPEG`، `WebP`، `BMP`، والإطار الأول من `GIF` عبر وضعها في `%USERPROFILE%\Pictures\Sarab`.

---

## التحميل والتشغيل السريع

1. حمّل ملف **`Sarab-v0.1.0-win64.zip`** من صفحة [**أحدث إصدار (Latest Release)**](https://github.com/ody09/sarab/releases/latest).
2. فك الضغط في أي مجلد.
3. شغّل **`sarab-manager.exe`** لاختيار الخلفية واضغط **Start worker** (أو شغّل **`sarab.exe`** مباشرة ليبدأ في شريط المهام).
4. لإضافة صورك الخاصة بدقة 2K أو غيرها، ضعها داخل **`%USERPROFILE%\Pictures\Sarab`** واضغط **Refresh**.

---

## قياسات الأداء واستهلاك الذاكرة

القياسات الفعلية على Windows 11 x64 (`2560×1440`، `150%` DPI):

| الإعداد | الخلفية | دقة الرسم الداخلية | FPS الفعلي | زمن الإطار | Working Set | Private RAM |
|---|---|---:|---:|---:|---:|---:|
| **Low @ 30 FPS** *(الافتراضي)* | `scene:aurora` | `1280×720` | ~28.4 fps | 11–18 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(الافتراضي)* | `scene:dunes` | `1280×720` | ~30.0 fps | ~7 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(الافتراضي)* | `scene:nebula` | `1280×720` | ~28–32 fps | 8–19 ms | ~16.4 MB | **~8.1 MB** |
| **Low @ 30 FPS** *(الافتراضي)* | صورة محلية | `1280×720` | ثابتة | 0 ms بالخمول | ~17.0 MB | **~8.1 MB** |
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

- لا يدعم حالياً تشغيل الفيديو (`MP4`/`WebM`) أو صور `GIF` المتحركة أو صفحات الويب أو `Live2D` أو حزم `.pkg`.
- التصيير الحالي يتم على المعالج (CPU)، لذا يُنصح بالإبقاء على جودة `Low` أو `Balanced` للاستخدام اليومي، وخاصةً مع مشهد `nebula`.
- في حال استخدام بدائل سطح مكتب ترسم غلافاً معتماً فوق `Progman`، سيعمل سراب خلف أيقونات النظام لكن الغلاف المعتم سيحجب عرضه.
- **الخطوة القادمة المقترحة:** دعم خلفيات الفيديو بدقة 2K/60fps عبر Windows Media Foundation + D3D11 المدمجين في النظام بدون مكتبات خارجية ثقيلة.

---

## الترخيص

رخصة [MIT](../LICENSE).

</div>
