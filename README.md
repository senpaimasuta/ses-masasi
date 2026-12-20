# Ses Masası

Windows için Türkçe, ücretsiz ve açık kaynaklı ses mikseri. Bilgisayarın sesini aynı anda birden fazla kulaklığa verir, mikrofonu ve ek bir girişi karıştırır, istersen kaydeder.

![Ses Masası, açık görünüm](docs/ekran.png)

![Ses Masası, koyu görünüm](docs/ekran-koyu.png)

[English](#english)

## Neler yapar

- **3 giriş:** mikrofon, ek giriş (yakalama kartı, ikinci mikrofon) ve bilgisayar sesi
- **4 çıkış (A1-A4):** kablolu, USB, Bluetooth ya da HDMI, hepsi aynı anda
- **Tam denetim:** tek tıkla ana kulaklık dahil bütün çıkışlar mikserden geçer, kapatınca Windows eski haline döner
- **Uygulama satırları:** oyun, Discord ya da müzik için ayrı satır aç, her birinin sesini ve gideceği kulaklıkları ayrı ayarla
- **Eşitle:** kulaklıkları kulağınla aynı ana getirirsin, ayar kulaklık başına hatırlanır
- **Sahneler:** Oyun, Yayın, Gece ya da kendi düzenin, tek tıkla
- **Yönlendirme tablosu:** hangi sesin hangi kulaklığa gittiğini tek bakışta görür, tek tıkla değiştirirsin
- **Açık ve koyu görünüm:** Windows'un temasına uyar, istersen Ayarlar'dan sabitlersin
- **Giriş başına:** 3 bantlı EQ, gürültü kapısı, kompresör, denge, mono, solo, susturma
- **Çıkış başına:** bas, tiz, 500 ms'ye kadar geciktirme, mono, susturma
- **Konuşurken kıs:** mikrofonda konuşurken bilgisayar sesini ya da yalnızca seçtiğin uygulamayı kendiliğinden kısar
- **Kayıt:** seçtiğin kanalları 24 bit WAV olarak `Müzik\Ses Masası` klasörüne yazar
- Her çıkışta sınırlayıcı: ses patlamaz
- Kulaklık çıkıp takılınca kendini toparlar, tepside çalışır, Windows ile başlayabilir

Kurulum ve internet bağlantısı gerektirmez. Tek dosyadır. Yalnızca Tam denetim için bilgisayarda bir sanal ses kablosu bulunmalıdır.

## Başlangıç

1. Sürümler (Releases) sayfasından `SesMasasi.exe` dosyasını indir ve aç. Program imzasız olduğu için Windows ilk açılışta uyarabilir: **Ek bilgi > Yine de çalıştır**.
2. **A1** Windows'un ana çıkışıdır ve hazır gelir. **Kulaklık ekle** ile diğerlerini bağla. Bilgisayar sesi hemen hepsine gider.
3. Mikrofon kullanacaksan **Mikrofon** satırına tıkla, sağdan cihazını seç ve tabloda gideceği kulaklıkları işaretle.

Bir kaynağa ya da kulaklığa tıklayınca ayarları sağda açılır. Bir düğmenin üstüne gelince ne işe yaradığı sol altta yazar. Çift tık sıfırlar, Shift ince ayar yapar, fare tekeri de çalışır.

## Tam denetim

Ana çıkıştaki sesi normalde Windows kendisi çalar. Mikser o çıkışa EQ ya da gecikme uygulayamaz, mikrofonu oraya ekleyemez ve diğer çıkışlar yaklaşık 60 ms geriden gelir. **Tam denetim** düğmesi bunu çözer:

- Ses önce sanal kabloya gider, mikser oradan alıp bütün kulaklıklara verir.
- [VB-CABLE](https://vb-audio.com/Cable/) ya da Voicemeeter kuruluysa kendiliğinden bulunur. İkisi de yoksa ücretsiz VB-CABLE'ı kurup bilgisayarı yeniden başlat.
- Windows ses tuşları çalışmaya devam eder.
- Düğmeyi ya da programı kapatınca Windows'un ana çıkışı eski haline döner. Program beklenmedik şekilde kapanırsa yeniden açman yeter.
- Sanal kablo sesi geçirmezse program birkaç saniye içinde kendiliğinden eski haline döner.

## Uygulama satırları

**Uygulama ekle**'ye bas ve o an ses çalan uygulamalardan birini seç. Uygulama kendi satırına geçer; sesi, EQ'su ve kulaklıkları ayrı olur. En çok üç satır açılır, geri kalan sesler **Bilgisayar** satırında kalır.

- Tam denetim ve Windows 10 sürüm 2004 (Mayıs 2020) ya da sonrası gerekir.
- Uygulama kapanınca satırı durur, yeniden açılınca ayarlarıyla devam eder. Satırı kaldırmak için sağdaki listeden **Satırı kaldır**'ı seç.
- Ayırma çalışmazsa ses kesilmez, bütün sesler birkaç saniye içinde yeniden Bilgisayar satırından çalar.
- Ayrılmış uygulama çalarken Windows'un bildirim sesleri duyulmayabilir. Yeni açılan bir uygulamanın ilk anı da (yarım saniyeden az) eksik kalabilir.

## Eşitle

![Eşitle](docs/esitle.png)

Bluetooth kulaklıklar geç çalar. **Kulaklıkları eşitle**'ye bas, iki kulaklığı birer kulağına tut ve çift tık tek tık olana kadar kaydır. Hangisi erkense o bekletilir. İkiden çok kulaklıkta sırayla devam eder.

## Sahneler

Sahneler üst çubukta sekme olarak durur, yanındaki üç noktadan kendi düzenini kaydedersin. Sahne bütün düğmeleri, faderleri ve yolları saklar; cihazlara ve gecikmelere dokunmaz. Uygulama satırlarının ayarları da sahneye girer. O satır yokken kaydedilmiş sahneler satıra dokunmaz. Dosyaları `%APPDATA%\SesMasasi\sahneler` klasöründedir, kopyalayıp paylaşabilirsin.

### Discord ya da OBS'e karışık ses göndermek

Boştaki bir çıkışa sanal kablo seç (ana çıkış olarak kullandığından farklı bir kablo olmalı), istediğin kanalları oraya yönlendir. Discord ya da OBS'te mikrofon olarak o kablonun **Output** ucunu seç.

## Sık karşılaşılanlar

| Durum | Çözüm |
|---|---|
| Bluetooth kulaklık geriden geliyor | **Kulaklıkları eşitle**'yi kullan |
| Ses iki kez duyuluyor | Tam denetim açıkken Voicemeeter'ı kapat |
| Bluetooth kulaklığın sesi boğuk | Onun mikrofonunu kullanma, ayrı bir mikrofon seç |
| "Başka program kullanıyor" | O cihazı tek başına kullanan programı kapat |
| "Mikrofon izni kapalı" | Windows Ayarları > Gizlilik > Mikrofon, masaüstü uygulamalarına izin ver |
| Uygulamanın sesi gelmiyor | Uygulama Windows'un ana çıkışını kullanmalı |

## Derleme

```sh
sudo apt install g++-mingw-w64-x86-64   # Windows'ta MSYS2 / MinGW-w64
./derle.sh                              # build/SesMasasi.exe
for t in testler/*.cpp; do g++ -O2 -std=c++17 -Isrc $t -o test && ./test; done
```

| Dosya | Görev |
|---|---|
| `src/resampler.h` | Cihazlar arası saat farkını düzelten örnekleme hızı çevirici |
| `src/effects.h` | EQ, gürültü kapısı, kompresör, sınırlayıcı |
| `src/mixer.h` | Yönlendirme ve karıştırma |
| `src/control.h` | Tam denetim, eşitleme ve sahne kuralları |
| `src/apps.h` | Uygulama satırlarının kuralları |
| `src/engine.h` | WASAPI yakalama, çalma ve kayıt |
| `src/app.h` | Ayarlar, cihazlar, Tam denetim |
| `src/theme.h`, `src/main.cpp` | Görünüm ve arayüz |

Windows 10 (1809) ve sonrası, 64 bit.

## English

Ses Masası ("sound desk") is a free, open-source audio mixer for Windows with a Turkish interface. It plays PC audio on up to four headphones or speakers at once, mixes in a microphone and one extra input, and records to 24-bit WAV. Each input has a 3-band EQ, noise gate, compressor and per-output routing; each output has tone controls, delay and a limiter. Full control mode routes the main output through the mixer with one click (needs VB-CABLE or Voicemeeter installed) and restores the Windows default on exit. Up to three apps (game, chat, music) can get their own row with separate volume, EQ and routing (Windows 10 2004 or later). An align-by-ear screen syncs Bluetooth and wired headphones, and scenes recall whole mixes. Light and dark themes follow Windows. It is a single portable file.

## Lisans

[MIT](LICENSE). VB-CABLE, VB-Audio'nun ürünüdür ve bu projeye dahil değildir. Yazı tipi [Public Sans](https://github.com/uswds/public-sans), SIL Open Font License 1.1 (`src/yazi`).
